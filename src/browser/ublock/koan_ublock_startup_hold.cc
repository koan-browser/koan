// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Start-up hold: no web page of a profile loads before that profile's uBlock
// Origin can filter it.
//
// uBlock Origin is a Manifest V2 extension with a persistent background page.
// At start-up its page starts in parallel with session restore, and it can
// filter only once it has read its filters back from storage, a few hundred
// milliseconds to several seconds later. On Chromium it can't make a request
// wait for that (its blocking webRequest listener has to answer at once; it
// only notes the tab as "not filtered"), and upstream holds navigations only
// for content scripts (UserScriptListener), not for a background page. So a
// restored tab used to load its ads (issue #839).
//
// The hold: from the moment a regular profile is added (before session
// restore starts its first navigation), every http and https navigation of
// that profile waits at WillStartRequest until the profile's uBlock Origin
// registers a webRequest.onResponseStarted listener. uBlock Origin adds that
// listener in webRequest.start(), which its start sequence calls only after
// the filtering engine is loaded and `readyToFilter` is set (js/start.js,
// js/traffic.js in the pinned release), and webRequest listeners reach the
// browser through the EventRouter (WebRequestAPI observes the same
// registration). A hold ends after kMaxHold whatever happens, so a broken or
// slow extension costs at most that once per start. No hold when uBlock Origin
// is not installed and enabled when the profile's extensions have loaded
// (removed, turned off, or not installed yet in a new profile).

#include <memory>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/containers/flat_map.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/one_shot_event.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "koan/browser/ublock/koan_ublock.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "url/gurl.h"

namespace koan::ublock {

namespace {

// The longest a profile's page loads wait. uBlock Origin was ready 2 to 15 s
// after its page started on a heavily loaded Linux machine (load average 60 to
// 90), well under a second on an idle one; past this, pages load unfiltered
// as they did before the hold.
constexpr base::TimeDelta kMaxHold = base::Seconds(10);

// uBlock Origin registers a listener for it only once it can filter.
constexpr char kReadyEvent[] = "webRequest.onResponseStarted";

// Why a hold ended.
enum class End { kReady, kNoUBlock, kTimeLimit };

class ProfileHold;

// Keeps one navigation at WillStartRequest while its profile is held.
class HoldThrottle : public content::NavigationThrottle {
 public:
  HoldThrottle(content::NavigationThrottleRegistry& registry,
               base::WeakPtr<ProfileHold> hold)
      : content::NavigationThrottle(registry), hold_(std::move(hold)) {}
  HoldThrottle(const HoldThrottle&) = delete;
  HoldThrottle& operator=(const HoldThrottle&) = delete;
  ~HoldThrottle() override = default;

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override;
  const char* GetNameForLogging() override { return "KoanUBlockStartupHold"; }

  // The hold is over: let the navigation go on.
  void Release() {
    if (deferred_) {
      deferred_ = false;
      Resume();
    }
  }

 private:
  base::WeakPtr<ProfileHold> hold_;
  bool deferred_ = false;
  base::WeakPtrFactory<HoldThrottle> weak_factory_{this};
};

// One profile's hold, from the profile being added until its uBlock Origin is
// ready, kMaxHold has passed, or it turns out there is no uBlock Origin to
// wait for. Lives as long as the profile, released or not.
class ProfileHold : public extensions::EventRouter::Observer,
                    public ProfileObserver {
 public:
  explicit ProfileHold(Profile* profile);
  ProfileHold(const ProfileHold&) = delete;
  ProfileHold& operator=(const ProfileHold&) = delete;
  ~ProfileHold() override;

  bool held() const { return held_; }
  void Defer(base::WeakPtr<HoldThrottle> throttle) {
    throttles_.push_back(std::move(throttle));
  }
  base::WeakPtr<ProfileHold> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

  // extensions::EventRouter::Observer:
  void OnListenerAdded(const extensions::EventListenerInfo& details) override;

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

 private:
  void OnExtensionsReady();
  void Release(End why);
  void StopObservingEvents();

  raw_ptr<Profile> profile_;
  raw_ptr<extensions::EventRouter> event_router_ = nullptr;
  bool held_ = true;
  const base::TimeTicks start_ = base::TimeTicks::Now();
  base::OneShotTimer time_limit_;
  std::vector<base::WeakPtr<HoldThrottle>> throttles_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WeakPtrFactory<ProfileHold> weak_factory_{this};
};

using HoldMap = base::flat_map<Profile*, std::unique_ptr<ProfileHold>>;

HoldMap& Holds() {
  static base::NoDestructor<HoldMap> holds;
  return *holds;
}

bool HasEnabledUBlock(Profile* profile) {
  auto* registry = extensions::ExtensionRegistry::Get(profile);
  return registry && registry->enabled_extensions().Contains(kUBlockOriginId);
}

HoldThrottle::ThrottleCheckResult HoldThrottle::WillStartRequest() {
  if (!hold_ || !hold_->held()) {
    return PROCEED;
  }
  deferred_ = true;
  hold_->Defer(weak_factory_.GetWeakPtr());
  return DEFER;
}

ProfileHold::ProfileHold(Profile* profile) : profile_(profile) {
  profile_observation_.Observe(profile);
  event_router_ = extensions::EventRouter::Get(profile);
  if (!event_router_) {
    held_ = false;
    return;
  }
  event_router_->RegisterObserver(this, kReadyEvent);
  time_limit_.Start(FROM_HERE, kMaxHold,
                    base::BindOnce(&ProfileHold::Release,
                                   base::Unretained(this), End::kTimeLimit));
  // Installed extensions are in the registry once the extension system is
  // ready (the end of ExtensionService::Init()), normally before the profile
  // is added; Post() runs the check on a later task either way.
  extensions::ExtensionSystem::Get(profile)->ready().Post(
      FROM_HERE, base::BindOnce(&ProfileHold::OnExtensionsReady,
                                weak_factory_.GetWeakPtr()));
}

ProfileHold::~ProfileHold() {
  StopObservingEvents();
}

void ProfileHold::OnListenerAdded(
    const extensions::EventListenerInfo& details) {
  // Only a listener of a running page counts: a lazy one is a registration
  // kept from an earlier run, and says nothing about the filters now.
  if (!held_ || details.is_lazy || details.extension_id != kUBlockOriginId ||
      details.browser_context.get() !=
          static_cast<content::BrowserContext*>(profile_.get())) {
    return;
  }
  Release(End::kReady);
}

void ProfileHold::OnProfileWillBeDestroyed(Profile* profile) {
  // Before the profile's keyed services, the EventRouter among them, go.
  // Deletes this.
  Holds().erase(profile);
}

void ProfileHold::OnExtensionsReady() {
  if (held_ && !HasEnabledUBlock(profile_)) {
    Release(End::kNoUBlock);
  }
}

void ProfileHold::Release(End why) {
  if (!held_) {
    return;
  }
  held_ = false;
  time_limit_.Stop();
  StopObservingEvents();
  const base::TimeDelta waited = base::TimeTicks::Now() - start_;
  if (why == End::kTimeLimit) {
    LOG(WARNING) << "uBlock Origin: not ready after " << waited.InMilliseconds()
                 << " ms, " << throttles_.size()
                 << " held page loads go on unfiltered";
  } else {
    VLOG(1) << "uBlock Origin: start-up hold over ("
            << (why == End::kReady ? "ready" : "not installed or off")
            << ") after " << waited.InMilliseconds() << " ms, "
            << throttles_.size() << " page loads held";
  }
  // Resume() runs the rest of a navigation's throttles, which can end other
  // navigations; work on a copy.
  std::vector<base::WeakPtr<HoldThrottle>> throttles;
  throttles.swap(throttles_);
  for (const base::WeakPtr<HoldThrottle>& throttle : throttles) {
    if (throttle) {
      throttle->Release();
    }
  }
}

void ProfileHold::StopObservingEvents() {
  if (event_router_) {
    event_router_->UnregisterObserver(this);
    event_router_ = nullptr;
  }
}

}  // namespace

void HoldPageLoadsUntilReady(Profile* profile) {
  CHECK(profile);
  if (Holds().contains(profile)) {
    return;
  }
  extensions::ExtensionSystem* system =
      extensions::ExtensionSystem::Get(profile);
  // Known already: nothing to wait for.
  if (!system ||
      (system->ready().is_signaled() && !HasEnabledUBlock(profile))) {
    return;
  }
  Holds().emplace(profile, std::make_unique<ProfileHold>(profile));
}

void MaybeAddStartupHoldThrottle(
    content::NavigationThrottleRegistry& registry) {
  if (Holds().empty()) {
    return;
  }
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  // uBlock Origin filters http and https only.
  if (!handle.GetURL().SchemeIsHTTPOrHTTPS()) {
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(handle.GetWebContents()->GetBrowserContext());
  auto it = Holds().find(profile);
  if (it == Holds().end() || !it->second->held()) {
    return;
  }
  registry.AddThrottle(
      std::make_unique<HoldThrottle>(registry, it->second->GetWeakPtr()));
}

}  // namespace koan::ublock
