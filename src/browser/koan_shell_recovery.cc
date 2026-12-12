// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_recovery.h"

#include <algorithm>

#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/process/kill.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/common/bindings_policy.h"
#include "content/public/common/url_constants.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/native_ui_types.h"
#include "url/gurl.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#elif BUILDFLAG(IS_MAC)
#include "koan/browser/koan_shell_recovery_mac.h"
#endif

namespace koan {

namespace {

// The first few crashes in a row reload the shell at once. After that it is
// most likely crashing on load, so each further reload waits twice as long as
// the one before, up to kMaxRetryDelay: a shell that keeps crashing doesn't
// spin a CPU, and one that crashed for a passing reason still comes back. A
// run of crashes ends once the shell has stayed up for kStableTime.
constexpr int kImmediateReloads = 3;
constexpr base::TimeDelta kFirstRetryDelay = base::Seconds(2);
constexpr base::TimeDelta kMaxRetryDelay = base::Seconds(60);
constexpr base::TimeDelta kStableTime = base::Seconds(30);

// How long the reload after the `crashes`-th crash in a row waits.
base::TimeDelta ReloadDelay(int crashes) {
  if (crashes <= kImmediateReloads) {
    return base::TimeDelta();
  }
  base::TimeDelta delay = kFirstRetryDelay;
  for (int i = kImmediateReloads + 1; i < crashes && delay < kMaxRetryDelay;
       ++i) {
    delay *= 2;
  }
  return std::min(delay, kMaxRetryDelay);
}

class ShellRecovery : public content::WebContentsObserver,
                      public content::WebContentsUserData<ShellRecovery> {
 public:
  ShellRecovery(const ShellRecovery&) = delete;
  ShellRecovery& operator=(const ShellRecovery&) = delete;
  ~ShellRecovery() override = default;

  // content::WebContentsObserver:
  void PrimaryMainFrameRenderProcessGone(
      base::TerminationStatus status) override {
    if (status == base::TERMINATION_STATUS_NORMAL_TERMINATION ||
        status == base::TERMINATION_STATUS_STILL_RUNNING) {
      return;  // Shutdown, not a crash.
    }
    // The shell stayed up long enough since its last reload: a new run.
    const base::TimeTicks now = base::TimeTicks::Now();
    if (last_reload_.is_null() || now - last_reload_ > kStableTime) {
      crashes_ = 0;
    }
    ++crashes_;
    ReleaseTabDrag();
    const base::TimeDelta delay = ReloadDelay(crashes_);
    LOG(ERROR) << "Koan shell renderer gone (status " << status << ", crash "
               << crashes_ << " in a row); reloading it in " << delay << ".";
    // Never from inside the observer call (the frame is still being torn
    // down), and a later crash replaces a reload still waiting.
    retry_timer_.Start(FROM_HERE, delay, this, &ShellRecovery::Reload);
  }

 private:
  friend class content::WebContentsUserData<ShellRecovery>;

  explicit ShellRecovery(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<ShellRecovery>(*contents) {}

  // A tab drag the shell started holds the window's mouse capture, and its
  // session expects the shell's drop target, which died with the renderer.
  // Losing capture cancels the drag (upstream's input adapters treat it as a
  // cancel), instead of a later mouse move finding no drop target.
  void ReleaseTabDrag() {
    gfx::NativeWindow window = web_contents()->GetTopLevelNativeWindow();
#if defined(USE_AURA)
    if (window && window->HasCapture()) {
      window->ReleaseCapture();
    }
#elif BUILDFLAG(IS_MAC)
    ReleaseTabDragCaptureMac(window);
#endif
  }

  void Reload() {
    // The timer may wait up to kMaxRetryDelay, and in that time the shell can
    // come back by another route (a reload over DevTools, a navigation from
    // other Koan code). WebContents::IsCrashed() turns false once the main
    // frame's renderer is recreated, so a shell that is back is left alone
    // instead of being reloaded under the user.
    if (!web_contents()->IsCrashed()) {
      return;
    }
    last_reload_ = base::TimeTicks::Now();
    web_contents()->GetController().Reload(content::ReloadType::NORMAL,
                                           /*check_for_repost=*/false);
  }

  base::TimeTicks last_reload_;
  int crashes_ = 0;
  base::OneShotTimer retry_timer_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ShellRecovery);

}  // namespace

void ReloadShellAfterCrash(content::WebContents* shell_contents) {
  ShellRecovery::CreateForWebContents(shell_contents);
}

content::WebContents* OpenShellURLInShell(
    content::WebContents* shell_contents,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>&
        navigation_handle_callback) {
  if (!params.url.SchemeIs(content::kChromeUIScheme) ||
      params.url.host() != chrome::kChromeUIWebuiBrowserHost ||
      params.disposition != WindowOpenDisposition::kCurrentTab) {
    return nullptr;
  }
  base::WeakPtr<content::NavigationHandle> handle =
      shell_contents->GetController().LoadURLWithParams(
          content::NavigationController::LoadURLParams(params));
  if (handle && navigation_handle_callback) {
    std::move(navigation_handle_callback).Run(*handle);
  }
  return shell_contents;
}

std::unique_ptr<content::WebUIController> CreateInertShellController(
    content::WebUI* web_ui) {
  web_ui->SetBindings(content::BindingsPolicySet());
  return std::make_unique<content::WebUIController>(web_ui);
}

}  // namespace koan
