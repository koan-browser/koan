// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_host_prefs.h"

#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"

namespace koan {

namespace {

HostPrefsSource g_source = nullptr;

}  // namespace

PrefService& KoanPrefsOf(content::BrowserContext* context) {
  PrefService* own = user_prefs::UserPrefs::Get(context);
  PrefService* host = g_source ? g_source(*own) : nullptr;
  return host ? *host : *own;
}

const PrefService& KoanPrefsFor(const PrefService& prefs) {
  const PrefService* host = g_source ? g_source(prefs) : nullptr;
  return host ? *host : prefs;
}

void SetHostPrefsSource(HostPrefsSource source) {
  g_source = source;
}

}  // namespace koan
