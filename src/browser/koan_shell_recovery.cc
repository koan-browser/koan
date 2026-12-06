// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_recovery.h"

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/process/kill.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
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
#include "url/gurl.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#endif

namespace koan {

namespace {

// More crashes than this within kCrashWindow and the shell stays down: it is
// most likely crashing on load, and reloading would spin a CPU.
constexpr int kMaxCrashes = 3;
constexpr base::TimeDelta kCrashWindow = base::Seconds(30);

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
    const base::TimeTicks now = base::TimeTicks::Now();
    if (now - window_start_ > kCrashWindow) {
      window_start_ = now;
      crashes_ = 0;
    }
    if (++crashes_ > kMaxCrashes) {
      LOG(ERROR) << "Koan shell crashed " << crashes_ << " times in "
                 << kCrashWindow << "; not reloading it again.";
      return;
    }
    // A tab drag the shell started holds the window's mouse capture, and its
    // session expects the shell's drop target, which died with the renderer.
    // Losing capture cancels the drag (upstream's input adapter treats it as
    // a cancel), instead of a later mouse move finding no drop target.
#if defined(USE_AURA)
    if (aura::Window* window = web_contents()->GetTopLevelNativeWindow();
        window && window->HasCapture()) {
      window->ReleaseCapture();
    }
#endif
    LOG(ERROR) << "Koan shell renderer gone (status " << status
               << "); reloading it.";
    // Not from inside the observer call: the frame is still being torn down.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&ShellRecovery::Reload, weak_factory_.GetWeakPtr()));
  }

 private:
  friend class content::WebContentsUserData<ShellRecovery>;

  explicit ShellRecovery(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<ShellRecovery>(*contents) {}

  void Reload() {
    web_contents()->GetController().Reload(content::ReloadType::NORMAL,
                                           /*check_for_repost=*/false);
  }

  base::TimeTicks window_start_;
  int crashes_ = 0;
  base::WeakPtrFactory<ShellRecovery> weak_factory_{this};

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
