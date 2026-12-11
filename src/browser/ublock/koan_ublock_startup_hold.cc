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
// slow extension costs at most that once per start; it then keeps watching,
// only to log when uBlock Origin did get ready (a limit too short and an
// extension that never got ready look different in the log). No hold when
// uBlock Origin is not installed and enabled when the profile's extensions
// have loaded (removed, turned off, or not installed yet in a new profile),
// and none with the kill switch koan::features::kKoanUBlockStartupHold off.
// The decisions are StartupHold's (koan_ublock_logic.h, unit-tested).

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/containers/flat_map.h"
#include "base/feature_list.h"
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
#include "koan/browser/koan_features.h"
#include "koan/browser/ublock/koan_ublock.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "koan/browser/ublock/koan_ublock_logic.h"
#include "url/gurl.h"

namespace koan::ublock {

namespace {

// The longest a profile's page loads wait, from when the profile is added.
// uBlock Origin was ready 5 to 20 s after launch on a heavily loaded Linux
// machine (load average 60 to 90, 8 restarts); on an idle one it is not
// measured yet. Past this, pages load unfiltered as they did before the hold.
// Agent decision, owner to pick the value from the first build's numbers.
constexpr base::TimeDelta kMaxHold = base::Seconds(10);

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
// wait for; after kMaxHold it watches on for a late ready. Lives as long as
// the profile, released or not.
class ProfileHold : public extensions::EventRouter::Observer,
                    public ProfileObserver {
 public:
  explicit ProfileHold(Profile* profile);
  ProfileHold(const ProfileHold&) = delete;
  ProfileHold& operator=(const ProfileHold&) = delete;
  ~ProfileHold() override;

  bool held() const { return state_.holds(); }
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
  void OnTimeLimit();
  // Does what `step` says, then stops what the new state no longer needs.
  void Apply(StartupHold::Step step);
  void ReleaseThrottles();
  void StopObservingEvents();

  raw_ptr<Profile> profile_;
  raw_ptr<extensions::EventRouter> event_router_ = nullptr;
  StartupHold state_;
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
    // Nothing would ever release the hold: give it up at once.
    state_.OnExtensionsReady(false);
    return;
  }
  event_router_->RegisterObserver(this, kStartupHoldReadyEvent);
  time_limit_.Start(
      FROM_HERE, kMaxHold,
      base::BindOnce(&ProfileHold::OnTimeLimit, base::Unretained(this)));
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
  if (!IsReadyListener(
          details.extension_id, details.is_lazy,
          details.browser_context.get() ==
              static_cast<content::BrowserContext*>(profile_.get()))) {
    return;
  }
  Apply(state_.OnReadyListener());
}

void ProfileHold::OnProfileWillBeDestroyed(Profile* profile) {
  // Before the profile's keyed services, the EventRouter among them, go.
  // Deletes this.
  Holds().erase(profile);
}

void ProfileHold::OnExtensionsReady() {
  Apply(state_.OnExtensionsReady(HasEnabledUBlock(profile_)));
}

void ProfileHold::OnTimeLimit() {
  Apply(state_.OnTimeLimit());
}

void ProfileHold::Apply(StartupHold::Step step) {
  if (step == StartupHold::Step::kNone) {
    return;
  }
  // Before any throttle resumes: the state is already the new one, so
  // nothing that runs from Resume() is held again or sees a stale timer.
  if (!state_.holds()) {
    time_limit_.Stop();
  }
  if (!state_.watches()) {
    StopObservingEvents();
  }
  const int64_t since_added =
      (base::TimeTicks::Now() - start_).InMilliseconds();
  switch (step) {
    case StartupHold::Step::kNone:
      break;
    case StartupHold::Step::kReleaseReady:
    case StartupHold::Step::kReleaseNoUBlock:
      VLOG(1) << "uBlock Origin: start-up hold over ("
              << (step == StartupHold::Step::kReleaseReady
                      ? "ready"
                      : "not installed or off")
              << ") after " << since_added << " ms, " << throttles_.size()
              << " page loads held";
      ReleaseThrottles();
      break;
    case StartupHold::Step::kReleaseTimeLimit:
      LOG(WARNING) << "uBlock Origin: not ready after " << since_added
                   << " ms, " << throttles_.size()
                   << " held page loads go on unfiltered";
      ReleaseThrottles();
      break;
    case StartupHold::Step::kLateReady:
      // Same level as the limit's warning: the pair tells a limit that was
      // too short from an extension that never got ready.
      LOG(WARNING) << "uBlock Origin: ready " << since_added
                   << " ms after the profile was added, after the start-up "
                      "hold's limit";
      break;
    case StartupHold::Step::kStopWatching:
      VLOG(1) << "uBlock Origin: not installed or off, " << since_added
              << " ms after the profile was added";
      break;
  }
}

void ProfileHold::ReleaseThrottles() {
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
  // The kill switch: no hold, no observer, no throttle.
  if (!base::FeatureList::IsEnabled(koan::features::kKoanUBlockStartupHold) ||
      Holds().contains(profile)) {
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
