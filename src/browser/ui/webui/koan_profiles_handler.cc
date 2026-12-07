// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/webui/koan_profiles_handler.h"

#include <optional>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/browser/ui/webui/extensions/extension_icon_source.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "extensions/common/constants.h"
#include "extensions/common/icons/extension_icon_set.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/shell_dialogs/selected_file_info.h"

namespace koan {

namespace {

const std::string* StringArg(const base::ListValue& args, size_t index) {
  return index < args.size() ? args[index].GetIfString() : nullptr;
}

// A profile's own settings (#759), for the page; none (null) with the flag
// off or for an id that isn't a profile's.
base::Value SettingsValue(Profile* host, const std::string& id) {
  const std::optional<SpaceProfileSettings> settings =
      GetSpaceProfileSettings(host, id);
  if (!settings) {
    return base::Value();
  }
  base::ListValue engines;
  for (const SpaceProfileSettings::SearchEngine& engine :
       settings->search_engines) {
    engines.Append(
        base::DictValue().Set("id", engine.id).Set("name", engine.name));
  }
  return base::Value(
      base::DictValue()
          .Set("searchEngines", std::move(engines))
          .Set("searchEngine", settings->search_engine)
          .Set("searchEngineManaged", settings->search_engine_managed)
          .Set("downloadFolder", settings->download_folder.LossyDisplayName())
          .Set("downloadFolderManaged", settings->download_folder_managed));
}

std::optional<SpaceProfilePage> PageArg(const std::string* page) {
  if (!page) {
    return std::nullopt;
  }
  if (*page == "extensions") {
    return SpaceProfilePage::kExtensions;
  }
  if (*page == "passwords") {
    return SpaceProfilePage::kPasswords;
  }
  if (*page == "autofill") {
    return SpaceProfilePage::kAutofill;
  }
  return std::nullopt;
}

std::optional<SpaceProfileProxyKind> ProxyKindArg(const std::string* kind) {
  if (!kind) {
    return std::nullopt;
  }
  if (*kind == "direct") {
    return SpaceProfileProxyKind::kDirect;
  }
  if (*kind == "server") {
    return SpaceProfileProxyKind::kServer;
  }
  if (*kind == "ssh") {
    return SpaceProfileProxyKind::kSsh;
  }
  return std::nullopt;
}

}  // namespace

// Tells the handler when a profile's search engines change (loaded, a
// default picked anywhere), until they shut down with their profile.
class KoanProfilesHandler::EnginesWatcher : public TemplateURLServiceObserver {
 public:
  EnginesWatcher(TemplateURLService* engines, base::RepeatingClosure changed)
      : changed_(std::move(changed)) {
    observation_.Observe(engines);
  }
  EnginesWatcher(const EnginesWatcher&) = delete;
  EnginesWatcher& operator=(const EnginesWatcher&) = delete;
  ~EnginesWatcher() override = default;

  // TemplateURLServiceObserver:
  void OnTemplateURLServiceChanged() override { changed_.Run(); }
  void OnTemplateURLServiceShuttingDown() override { observation_.Reset(); }

 private:
  const base::RepeatingClosure changed_;
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      observation_{this};
};

// Tells the handler when a profile's downloads folder changes (also in that
// profile's own chrome://settings, #816), until the profile goes.
class KoanProfilesHandler::DownloadsWatcher : public ProfileObserver {
 public:
  DownloadsWatcher(Profile* profile, const base::RepeatingClosure& changed) {
    observation_.Observe(profile);
    registrar_.Init(profile->GetPrefs());
    registrar_.Add(::prefs::kDownloadDefaultDirectory, changed);
  }
  DownloadsWatcher(const DownloadsWatcher&) = delete;
  DownloadsWatcher& operator=(const DownloadsWatcher&) = delete;
  ~DownloadsWatcher() override = default;

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    registrar_.Reset();
    observation_.Reset();
  }

 private:
  PrefChangeRegistrar registrar_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
};

KoanProfilesHandler::KoanProfilesHandler(Profile& profile)
    : profile_(profile) {}

KoanProfilesHandler::~KoanProfilesHandler() {
  // A dialog still open must not call back.
  if (select_folder_dialog_) {
    select_folder_dialog_->ListenerDestroyed();
  }
}

void KoanProfilesHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "koanGetProfiles", base::BindRepeating(&KoanProfilesHandler::HandleGet,
                                             base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanGetProfileSizes",
      base::BindRepeating(&KoanProfilesHandler::HandleGetSizes,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanRenameProfile",
      base::BindRepeating(&KoanProfilesHandler::HandleRename,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanSetProfileColor",
      base::BindRepeating(&KoanProfilesHandler::HandleSetColor,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanClearProfileData",
      base::BindRepeating(&KoanProfilesHandler::HandleClearData,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanDeleteProfile",
      base::BindRepeating(&KoanProfilesHandler::HandleDelete,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanShowProfileExtensions",
      base::BindRepeating(&KoanProfilesHandler::HandleShowExtensions,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanCreateProfile",
      base::BindRepeating(&KoanProfilesHandler::HandleCreate,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanSetProfileSearchEngine",
      base::BindRepeating(&KoanProfilesHandler::HandleSetSearchEngine,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanChooseProfileDownloadFolder",
      base::BindRepeating(&KoanProfilesHandler::HandleChooseDownloadFolder,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanShowProfilePage",
      base::BindRepeating(&KoanProfilesHandler::HandleShowPage,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanMoveSpaceToProfile",
      base::BindRepeating(&KoanProfilesHandler::HandleMoveSpace,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanSetProfileProxy",
      base::BindRepeating(&KoanProfilesHandler::HandleSetProxy,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "koanReconnectProfileProxy",
      base::BindRepeating(&KoanProfilesHandler::HandleReconnectProxy,
                          base::Unretained(this)));
}

void KoanProfilesHandler::OnJavascriptAllowed() {
  pref_change_registrar_.Init(profile_->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kUserContainers,
      base::BindRepeating(&KoanProfilesHandler::OnProfilesChanged,
                          base::Unretained(this)));
  extension_registry_observation_.Observe(
      extensions::ExtensionRegistry::Get(&*profile_));
  if (real_profiles::IsEnabled()) {
    if (ProfileManager* manager = g_browser_process->profile_manager()) {
      profile_manager_observation_.Observe(manager);
    }
    local_state_registrar_.Init(g_browser_process->local_state());
    local_state_registrar_.Add(
        prefs::kRealProfiles,
        base::BindRepeating(&KoanProfilesHandler::OnProfilesChanged,
                            base::Unretained(this)));
    // A profile's SSH tunnel connecting or failing (#795).
    if (KoanSpaceTunnels* tunnels = KoanSpaceTunnels::For(&*profile_)) {
      tunnels_observation_.Observe(tunnels);
    }
  }
}

void KoanProfilesHandler::OnJavascriptDisallowed() {
  pref_change_registrar_.Reset();
  local_state_registrar_.Reset();
  extension_registry_observation_.Reset();
  profile_manager_observation_.Reset();
  tunnels_observation_.Reset();
  spaces_subscriptions_.clear();
  engines_watchers_.clear();
  downloads_watchers_.clear();
  // Replies still on their way were for the page that went.
  weak_factory_.InvalidateWeakPtrs();
  profiles_changed_scheduled_ = false;
}

void KoanProfilesHandler::HandleGet(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1u);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], Profiles());
}

void KoanProfilesHandler::HandleGetSizes(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1u);
  AllowJavascript();
  GetSpaceProfileSizes(
      &*profile_, base::BindOnce(&KoanProfilesHandler::OnSizes,
                                 weak_factory_.GetWeakPtr(), args[0].Clone()));
}

void KoanProfilesHandler::HandleRename(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  const std::string* name = StringArg(args, 2);
  ResolveJavascriptCallback(
      args[0],
      id && name &&
          RenameSpaceProfile(&*profile_, *id, base::UTF8ToUTF16(*name)));
}

void KoanProfilesHandler::HandleSetColor(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  const std::optional<int> color = args[2].GetIfInt();
  ResolveJavascriptCallback(
      args[0], id && color && SetSpaceProfileColor(&*profile_, *id, *color));
}

void KoanProfilesHandler::HandleClearData(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  if (!id || !ClearSpaceProfileData(
                 &*profile_, *id,
                 base::BindOnce(&KoanProfilesHandler::Resolve,
                                weak_factory_.GetWeakPtr(), args[0].Clone(),
                                /*ok=*/true))) {
    ResolveJavascriptCallback(args[0], false);
  }
}

void KoanProfilesHandler::HandleDelete(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  if (!id || !DeleteSpaceProfile(
                 &*profile_, *id,
                 base::BindOnce(&KoanProfilesHandler::Resolve,
                                weak_factory_.GetWeakPtr(), args[0].Clone(),
                                /*ok=*/true))) {
    ResolveJavascriptCallback(args[0], false);
  }
}

void KoanProfilesHandler::HandleShowExtensions(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  ResolveJavascriptCallback(
      args[0], id && ShowSpaceProfileExtensions(
                         &*profile_, web_ui()->GetWebContents(), *id));
}

void KoanProfilesHandler::HandleCreate(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2u);
  AllowJavascript();
  const std::string* name = StringArg(args, 1);
  const std::optional<std::string> id =
      name ? CreateSpaceProfile(&*profile_, base::UTF8ToUTF16(*name))
           : std::nullopt;
  ResolveJavascriptCallback(args[0], id ? base::Value(*id) : base::Value());
}

void KoanProfilesHandler::HandleSetSearchEngine(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  const std::string* engine = StringArg(args, 2);
  const bool ok =
      id && engine && SetSpaceProfileSearchEngine(&*profile_, *id, *engine);
  ResolveJavascriptCallback(args[0], ok);
  if (!ok) {
    // The select shows the engine that is the default.
    OnProfilesChanged();
  }
}

void KoanProfilesHandler::HandleChooseDownloadFolder(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 2u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  Profile* target = id ? SpaceProfileOf(&*profile_, *id) : nullptr;
  DownloadPrefs* downloads =
      target ? DownloadPrefs::FromBrowserContext(target) : nullptr;
  // One dialog at a time, as Chromium's Settings.
  if (!downloads || downloads->IsDownloadPathManaged() ||
      select_folder_dialog_) {
    ResolveJavascriptCallback(args[0], false);
    return;
  }
  select_folder_profile_ = *id;
  select_folder_callback_ = args[0].Clone();
  select_folder_dialog_ = ui::SelectFileDialog::Create(
      this,
      std::make_unique<ChromeSelectFilePolicy>(web_ui()->GetWebContents()));
  ui::SelectFileDialog::FileTypeInfo info;
  info.allowed_paths = ui::SelectFileDialog::FileTypeInfo::NATIVE_PATH;
  select_folder_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_FOLDER, u"Downloads folder",
      downloads->DownloadPath(), &info, 0, base::FilePath::StringType(),
      web_ui()->GetWebContents()->GetTopLevelNativeWindow());
}

void KoanProfilesHandler::OnProfileAdded(Profile* profile) {
  if (!real_profiles::DirOf(profile).empty()) {
    ScheduleProfilesChanged();
  }
}

void KoanProfilesHandler::OnProfileManagerDestroying() {
  profile_manager_observation_.Reset();
}

void KoanProfilesHandler::FileSelected(const ui::SelectedFileInfo& file,
                                       int index) {
  select_folder_dialog_ = nullptr;
  // (The profile may have gone while the dialog was open: false.)
  const bool ok = SetSpaceProfileDownloadFolder(
      &*profile_, select_folder_profile_, file.path());
  if (IsJavascriptAllowed()) {
    ResolveJavascriptCallback(select_folder_callback_, ok);
  }
  select_folder_callback_ = base::Value();
  OnProfilesChanged();
}

void KoanProfilesHandler::FileSelectionCanceled() {
  select_folder_dialog_ = nullptr;
  if (IsJavascriptAllowed()) {
    ResolveJavascriptCallback(select_folder_callback_, false);
  }
  select_folder_callback_ = base::Value();
}

void KoanProfilesHandler::HandleShowPage(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  const std::optional<SpaceProfilePage> page = PageArg(StringArg(args, 2));
  ResolveJavascriptCallback(
      args[0], id && page &&
                   ShowSpaceProfilePage(&*profile_, web_ui()->GetWebContents(),
                                        *id, *page));
}

void KoanProfilesHandler::HandleMoveSpace(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3u);
  AllowJavascript();
  const std::string* space = StringArg(args, 1);
  const std::string* target = StringArg(args, 2);
  ResolveJavascriptCallback(
      args[0],
      space && target && MoveSpaceToProfile(&*profile_, *space, *target));
}

void KoanProfilesHandler::HandleSetProxy(const base::ListValue& args) {
  CHECK_EQ(args.size(), 4u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  const std::optional<SpaceProfileProxyKind> kind =
      ProxyKindArg(StringArg(args, 2));
  const std::string* text = StringArg(args, 3);
  ResolveJavascriptCallback(
      args[0], id && kind && text &&
                   SetSpaceProfileProxy(&*profile_, *id, *kind, *text));
}

void KoanProfilesHandler::HandleReconnectProxy(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2u);
  AllowJavascript();
  const std::string* id = StringArg(args, 1);
  ResolveJavascriptCallback(args[0],
                            id && ReconnectSpaceProfileProxy(&*profile_, *id));
}

void KoanProfilesHandler::OnSpaceTunnelsChanged() {
  ScheduleProfilesChanged();
}

void KoanProfilesHandler::OnExtensionInstalled(
    content::BrowserContext* browser_context,
    const extensions::Extension* extension,
    bool is_update) {
  OnProfilesChanged();
}

void KoanProfilesHandler::OnExtensionUninstalled(
    content::BrowserContext* browser_context,
    const extensions::Extension* extension,
    extensions::UninstallReason reason) {
  OnProfilesChanged();
}

void KoanProfilesHandler::OnSizes(base::Value callback_id,
                                  base::flat_map<std::string, int64_t> sizes) {
  if (!IsJavascriptAllowed()) {
    return;
  }
  base::DictValue bytes;
  for (const auto& [id, size] : sizes) {
    // (A double: base::Value has no 64-bit integers.)
    bytes.Set(id, static_cast<double>(size));
  }
  ResolveJavascriptCallback(callback_id, bytes);
}

void KoanProfilesHandler::Resolve(base::Value callback_id, bool ok) {
  if (IsJavascriptAllowed()) {
    ResolveJavascriptCallback(callback_id, ok);
  }
}

void KoanProfilesHandler::OnProfilesChanged() {
  if (IsJavascriptAllowed()) {
    FireWebUIListener("koan-profiles-changed", Profiles());
  }
}

void KoanProfilesHandler::ScheduleProfilesChanged() {
  if (profiles_changed_scheduled_) {
    return;
  }
  profiles_changed_scheduled_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<KoanProfilesHandler> handler) {
                       if (handler) {
                         handler->profiles_changed_scheduled_ = false;
                         handler->OnProfilesChanged();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void KoanProfilesHandler::WatchShownProfiles() {
  spaces_subscriptions_.clear();
  engines_watchers_.clear();
  downloads_watchers_.clear();
  if (!IsJavascriptAllowed() ||
      !SpaceProfileOf(&*profile_, kDefaultSpaceProfileId)) {
    return;
  }
  const base::RepeatingClosure changed =
      base::BindRepeating(&KoanProfilesHandler::ScheduleProfilesChanged,
                          weak_factory_.GetWeakPtr());
  // A Space that moves to another profile (here, its menu, window sync).
  const base::RepeatingClosure spaces_changed = base::BindRepeating(
      &KoanProfilesHandler::OnSpacesChanged, weak_factory_.GetWeakPtr());
  ProfileBrowserCollection::GetForProfile(&*profile_)
      ->ForEach([&](BrowserWindowInterface* browser) {
        if (KoanWorkspaceController* spaces =
                KoanWorkspaceController::FromTabStrip(
                    browser->GetTabStripModel())) {
          spaces_subscriptions_.push_back(
              spaces->AddSpacesChangedCallback(spaces_changed));
        }
        return true;
      });
  shown_spaces_ = SpacesKey();
  // Each profile's search engines, loaded now if they weren't.
  std::vector<std::string> ids = {kDefaultSpaceProfileId};
  for (const real_profiles::KoanProfile& listed :
       real_profiles::GetProfiles()) {
    ids.push_back(listed.dir);
  }
  for (const std::string& id : ids) {
    Profile* target = SpaceProfileOf(&*profile_, id);
    if (target) {
      downloads_watchers_.push_back(
          std::make_unique<DownloadsWatcher>(target, changed));
    }
    TemplateURLService* engines =
        target ? TemplateURLServiceFactory::GetForProfile(target) : nullptr;
    if (!engines) {
      continue;
    }
    engines_watchers_.push_back(
        std::make_unique<EnginesWatcher>(engines, changed));
    if (!engines->loaded()) {
      engines->Load();
    }
  }
}

void KoanProfilesHandler::OnSpacesChanged() {
  if (SpacesKey() != shown_spaces_) {
    ScheduleProfilesChanged();
  }
}

std::vector<std::string> KoanProfilesHandler::SpacesKey() {
  std::vector<std::string> key;
  ProfileBrowserCollection::GetForProfile(&*profile_)
      ->ForEach([&](BrowserWindowInterface* browser) {
        if (KoanWorkspaceController* spaces =
                KoanWorkspaceController::FromTabStrip(
                    browser->GetTabStripModel())) {
          for (const KoanWorkspaceController::SpaceInfo& space :
               spaces->GetSpaces()) {
            key.push_back(base::StrCat({space.id.ToString(), " ", space.profile,
                                        " ", base::UTF16ToUTF8(space.name)}));
          }
        }
        return true;
      });
  return key;
}

base::DictValue KoanProfilesHandler::Profiles() {
  WatchShownProfiles();
  base::ListValue profiles;
  for (const SpaceProfileInfo& info :
       GetSpaceProfiles(&*profile_, web_ui()->GetWebContents())) {
    base::ListValue spaces;
    for (const std::u16string& space : info.spaces) {
      spaces.Append(space);
    }
    base::ListValue space_ids;
    for (const std::string& space : info.space_ids) {
      space_ids.Append(space);
    }
    base::Value proxy;
    if (!info.proxy.empty() || !info.proxy_ssh.empty() ||
        info.proxy_disconnected) {
      proxy = base::Value(base::DictValue()
                              .Set("server", info.proxy)
                              .Set("ssh", info.proxy_ssh)
                              .Set("state", info.proxy_state)
                              .Set("disconnected", info.proxy_disconnected));
    }
    // (32 pixels, drawn at 16: sharp on a Retina screen.)
    base::ListValue extensions_off;
    for (const SpaceProfileInfo::OffExtension& extension :
         info.extensions_off) {
      extensions_off.Append(
          base::DictValue()
              .Set("id", extension.id)
              .Set("name", extension.name)
              .Set("icon",
                   extensions::ExtensionIconSource::GetIconURL(
                       extension.id, extension_misc::EXTENSION_ICON_SMALL,
                       ExtensionIconSet::Match::kBigger,
                       /*grayscale=*/false)
                       .spec()));
    }
    profiles.Append(base::DictValue()
                        .Set("id", info.id)
                        .Set("name", info.name)
                        .Set("color", info.color)
                        .Set("real", info.real)
                        .Set("spaces", std::move(spaces))
                        .Set("spaceIds", std::move(space_ids))
                        .Set("settings", SettingsValue(&*profile_, info.id))
                        .Set("openTabs", info.open_tabs)
                        .Set("essentials", info.essentials)
                        .Set("pinnedTabs", info.pinned_tabs)
                        .Set("proxy", std::move(proxy))
                        .Set("extensionsOff", std::move(extensions_off)));
  }
  // The swatches in the colours the browser draws them in (light or dark).
  const ui::ColorProvider& provider =
      web_ui()->GetWebContents()->GetColorProvider();
  base::ListValue colors;
  for (const SpaceProfileColor& color : GetSpaceProfileColors()) {
    colors.Append(base::DictValue()
                      .Set("color", color.color)
                      .Set("name", color.name)
                      .Set("css", color_utils::SkColorToRgbaString(
                                      provider.GetColor(color.dot))));
  }
  base::DictValue result = base::DictValue()
                               .Set("profiles", std::move(profiles))
                               .Set("colors", std::move(colors))
                               .Set("real", real_profiles::IsEnabled());
  // Default, the host (#759): its own settings, and no delete.
  base::Value default_settings =
      SettingsValue(&*profile_, kDefaultSpaceProfileId);
  if (!default_settings.is_none()) {
    result.Set("defaultProfile",
               base::DictValue()
                   .Set("id", kDefaultSpaceProfileId)
                   .Set("name", "Default")
                   .Set("settings", std::move(default_settings)));
  }
  return result;
}

}  // namespace koan
