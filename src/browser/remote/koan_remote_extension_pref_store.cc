// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_extension_pref_store.h"

#include <set>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/writeable_pref_store.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "extensions/browser/extension_pref_store.h"
#include "extensions/browser/extension_pref_value_map.h"
#include "koan/browser/remote/koan_remote_prefs.h"

namespace koan::remote {

namespace {

class RemoteExtensionPrefStore;

// Every store alive. Pref stores live on the UI thread.
std::set<raw_ptr<RemoteExtensionPrefStore>>& Stores() {
  static base::NoDestructor<std::set<raw_ptr<RemoteExtensionPrefStore>>> stores;
  return *stores;
}

class RemoteExtensionPrefStore : public ExtensionPrefStore {
 public:
  RemoteExtensionPrefStore(content::BrowserContext* original_context,
                           ExtensionPrefValueMap* extension_pref_value_map,
                           bool incognito_pref_store)
      : ExtensionPrefStore(extension_pref_value_map, incognito_pref_store),
        original_context_(original_context->GetWeakPtr()) {
    Stores().insert(this);
    // ExtensionPrefStore's constructor already copied the map's current
    // values (ExtensionPrefValueMap::AddObserver() calls
    // OnPrefValueChanged() for every key it holds), through its own
    // OnPrefValueChanged(): a base class constructor doesn't reach this
    // override. Nothing reads this store yet, so take the blocked values out
    // now, before Profile::CreateExtensionPrefStore() hands it to a
    // PrefService. (The regular profile's map is still empty here: its
    // stored values load when ExtensionPrefs is made, after the prefs.)
    Update();
  }
  RemoteExtensionPrefStore(const RemoteExtensionPrefStore&) = delete;
  RemoteExtensionPrefStore& operator=(const RemoteExtensionPrefStore&) = delete;

  bool IsFor(const content::BrowserContext* original_context) const {
    return original_context_.get() == original_context;
  }

  // Reads the blocked prefs from the map again.
  void Update() {
    if (map_gone_) {
      return;
    }
    for (const char* key : ExtensionBlockedRemotePrefs()) {
      OnPrefValueChanged(key);
    }
  }

  // ExtensionPrefValueMap::Observer:
  void OnPrefValueChanged(const std::string& key) override {
    // Every extension value reaches the PrefService through this one call
    // (SetExtensionPref(), RemoveExtensionPref(), an extension enabled or
    // disabled, AddObserver()), so a value hidden here is never read.
    if (IsExtensionBlockedRemotePref(key) &&
        HidesExtensionProxyValues(OriginalPrefs())) {
      UpdateWhenLoaded();
      RemoveValue(key, WriteablePrefStore::DEFAULT_PREF_WRITE_FLAGS);
      return;
    }
    ExtensionPrefStore::OnPrefValueChanged(key);
  }
  void OnExtensionPrefValueMapDestruction() override {
    map_gone_ = true;
    ExtensionPrefStore::OnExtensionPrefValueMapDestruction();
  }

 protected:
  ~RemoteExtensionPrefStore() override { Stores().erase(this); }

 private:
  // The original profile's prefs; null while they don't exist yet (the
  // regular store is made before its PrefService) or once the profile is
  // gone, which hides the values (fail closed) until Update().
  const PrefService* OriginalPrefs() const {
    content::BrowserContext* context = original_context_.get();
    if (!context || !user_prefs::UserPrefs::IsInitialized(context)) {
      return nullptr;
    }
    return user_prefs::UserPrefs::Get(context);
  }

  // A value hidden because the original profile's prefs were still loading
  // (HidesExtensionProxyValues() fails closed then) is read again once they
  // have loaded, when the setting is known: a profile that isn't remote gets
  // it back, and the PrefService's observers hear of it (ValueMapPrefStore
  // notifies on every change). Its init observers run after Koan's load hook
  // (added first, in CreateProfilePrefService()), so after the dev switch.
  void UpdateWhenLoaded() {
    content::BrowserContext* context = original_context_.get();
    if (waiting_for_load_ || !context ||
        !user_prefs::UserPrefs::IsInitialized(context)) {
      return;
    }
    PrefService* prefs = user_prefs::UserPrefs::Get(context);
    if (prefs->GetInitializationStatus() !=
        PrefService::INITIALIZATION_STATUS_WAITING) {
      return;
    }
    waiting_for_load_ = true;
    // The PrefService may outlive this store (an Incognito's), so weak.
    prefs->AddPrefInitObserver(base::BindOnce(
        [](base::WeakPtr<RemoteExtensionPrefStore> store, bool) {
          if (store) {
            store->waiting_for_load_ = false;
            store->Update();
          }
        },
        weak_factory_.GetWeakPtr()));
  }

  const base::WeakPtr<content::BrowserContext> original_context_;
  // ExtensionPrefStore CHECKs the map in OnPrefValueChanged().
  bool map_gone_ = false;
  // UpdateWhenLoaded() is waiting for the original profile's prefs.
  bool waiting_for_load_ = false;
  base::WeakPtrFactory<RemoteExtensionPrefStore> weak_factory_{this};
};

}  // namespace

scoped_refptr<PrefStore> CreateExtensionPrefStore(
    content::BrowserContext* original_context,
    ExtensionPrefValueMap* extension_pref_value_map,
    bool incognito_pref_store) {
  return base::MakeRefCounted<RemoteExtensionPrefStore>(
      original_context, extension_pref_value_map, incognito_pref_store);
}

void UpdateExtensionPrefStores(content::BrowserContext* original_context) {
  // A copy: an update notifies the PrefService's observers synchronously.
  const std::vector<raw_ptr<RemoteExtensionPrefStore>> stores(Stores().begin(),
                                                              Stores().end());
  for (RemoteExtensionPrefStore* store : stores) {
    if (Stores().contains(store) && store->IsFor(original_context)) {
      store->Update();
    }
  }
}

}  // namespace koan::remote
