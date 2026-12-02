// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/webui/koan_welcome_handler.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/importer/importer_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/regional_capabilities/regional_capabilities_service_factory.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/prefs/pref_service.h"
#include "components/regional_capabilities/regional_capabilities_service.h"
#include "components/search_engines/choice_made_location.h"
#include "components/search_engines/search_engine_choice/search_engine_choice_utils.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "koan/browser/importer/koan_import_platform.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_one_click_import.h"
#include "koan/browser/importer/koan_replace_import.h"
#include "koan/browser/importer/koan_site_storage_restart.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_welcome_shortcuts.h"
#include "koan/browser/ui/webui/koan_welcome_host.h"
#include "third_party/search_engines_data/resources/definitions/prepopulated_engines.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

namespace koan {

namespace {

// Zen's list leaves out Wikipedia and eBay (ZenWelcome.mjs).
bool IsExcludedEngine(const std::u16string& name) {
  const std::u16string lower = base::ToLowerASCII(name);
  return lower.find(u"wikipedia") != std::u16string::npos ||
         lower.find(u"ebay") != std::u16string::npos;
}

// Brave Search, Koan's suggested engine (#181): a prepopulated engine of
// Chromium's (prepopulated_engines.json), in most regions' lists already.
const TemplateURLPrepopulateData::PrepopulatedEngine& BraveEngine() {
  return TemplateURLPrepopulateData::brave;
}

// The engine's mark on the search step (welcome_icons/engine-<name>.svg),
// by Chromium's prepopulated engine, bundled so every row has its logo on a
// fresh profile and offline (#632). Chromium's own choice screen shows logos
// only in Google Chrome builds (IDR_*_IMAGE from the internal
// search_engines_data resources), and a favicon exists only after a visit;
// nothing is fetched here before the user chooses. The marks are from Simple
// Icons (CC0), and Bing's, Yahoo's and Yandex's, which Simple Icons left out at
// their owners' request, from Bootstrap Icons and Tabler Icons (MIT). An
// engine with none (a few regions' smaller ones) keeps its initial. All of a
// brand's regional engines share its id (yahoo_in is yahoo's 2).
std::string_view EngineMark(int prepopulate_id) {
  namespace data = TemplateURLPrepopulateData;
  static constexpr std::pair<const data::PrepopulatedEngine*, std::string_view>
      kMarks[] = {
          {&data::baidu, "engine-baidu"},
          {&data::bing, "engine-bing"},
          {&data::brave, "engine-brave"},
          {&data::duckduckgo, "engine-duckduckgo"},
          {&data::ecosia, "engine-ecosia"},
          {&data::google, "engine-google"},
          {&data::mojeek, "engine-mojeek"},
          {&data::naver, "engine-naver"},
          {&data::perplexity, "engine-perplexity"},
          {&data::qwant, "engine-qwant"},
          {&data::sogou, "engine-sogou"},
          {&data::startpage, "engine-startpage"},
          {&data::yahoo, "engine-yahoo"},
          {&data::yandex_ru, "engine-yandex"},
      };
  for (const auto& [engine, mark] : kMarks) {
    if (engine->id == prepopulate_id) {
      return mark;
    }
  }
  return std::string_view();
}

// The search step's row for an engine: its id, name and mark (empty for the
// initial).
base::DictValue EngineRow(int prepopulate_id, std::u16string_view name) {
  return base::DictValue()
      .Set("id", prepopulate_id)
      .Set("name", name)
      .Set("mark", EngineMark(prepopulate_id));
}

const KoanWelcomeHost* GetHost(content::WebUI* web_ui) {
  return KoanWelcomeHost::FromWebContents(web_ui->GetWebContents());
}

// The items of an import, for the page: [{bit, label}], with each one's
// progress when `import` runs.
std::string_view ModeName(KoanWelcomeMode mode) {
  switch (mode) {
    case KoanWelcomeMode::kFirstRun:
      return "firstRun";
    case KoanWelcomeMode::kSetupAgain:
      return "setupAgain";
    case KoanWelcomeMode::kReplace:
      return "replace";
    case KoanWelcomeMode::kReplaceChoose:
      return "replaceChoose";
    case KoanWelcomeMode::kReplaceImport:
      return "replaceImport";
  }
}

bool IsReplaceMode(KoanWelcomeMode mode) {
  return mode == KoanWelcomeMode::kReplace ||
         mode == KoanWelcomeMode::kReplaceChoose;
}

base::ListValue ItemRows(uint16_t items,
                         const importer::OneClickImport* import = nullptr) {
  base::ListValue rows;
  for (const importer::OneClickItem& item : importer::ListItems(items)) {
    base::DictValue row =
        base::DictValue().Set("bit", item.bit).Set("label", item.label);
    if (import) {
      switch (import->item_state(item.bit)) {
        case importer::OneClickImport::ItemState::kPending:
          row.Set("state", "pending");
          break;
        case importer::OneClickImport::ItemState::kActive:
          row.Set("state", "active");
          break;
        case importer::OneClickImport::ItemState::kDone:
          row.Set("state", "done");
          break;
      }
    }
    rows.Append(std::move(row));
  }
  return rows;
}

// Whether the page says, before the import, that macOS asks once for the
// browser's key (only macOS asks; Linux's keyring doesn't).
bool ShowsKeychainNote(const user_data_importer::SourceProfile& source,
                       uint16_t items) {
#if BUILDFLAG(IS_MAC)
  return importer::NeedsSafeStorageKey(source, items);
#else
  return false;
#endif
}

}  // namespace

KoanWelcomeHandler::KoanWelcomeHandler(Profile* profile) : profile_(profile) {}

KoanWelcomeHandler::~KoanWelcomeHandler() = default;

void KoanWelcomeHandler::OnJavascriptDisallowed() {
  // The page's renderer is gone or reloading: no answer to its old request.
  weak_factory_.InvalidateWeakPtrs();
  importer_list_.reset();
  engines_loaded_ = {};
  data_timeout_.Stop();
  callback_id_.reset();
  // A wait for the browser to quit ends; an import already running finishes
  // on its own.
  one_click_.reset();
  replace_waiter_.reset();
}

void KoanWelcomeHandler::RegisterMessages() {
  const auto add = [this](const char* name, auto method) {
    web_ui()->RegisterMessageCallback(
        name, base::BindRepeating(method, base::Unretained(this)));
  };
  add("getWelcomeData", &KoanWelcomeHandler::HandleGetWelcomeData);
  add("setShortcuts", &KoanWelcomeHandler::HandleSetShortcuts);
  add("import", &KoanWelcomeHandler::HandleImport);
  add("startImport", &KoanWelcomeHandler::HandleStartImport);
  add("cancelImport", &KoanWelcomeHandler::HandleCancelImport);
  add("getDefaultBrowser", &KoanWelcomeHandler::HandleGetDefaultBrowser);
  add("setDefaultBrowser", &KoanWelcomeHandler::HandleSetDefaultBrowser);
  add("replaceWith", &KoanWelcomeHandler::HandleReplaceWith);
  add("cancelReplace", &KoanWelcomeHandler::HandleCancelReplace);
  add("restorePrevious", &KoanWelcomeHandler::HandleRestorePrevious);
  add("setSearchEngine", &KoanWelcomeHandler::HandleSetSearchEngine);
  add("finish", &KoanWelcomeHandler::HandleFinish);
  add("skip", &KoanWelcomeHandler::HandleSkip);
  add("startWindowDrag", &KoanWelcomeHandler::HandleStartWindowDrag);
  add("endWindowDrag", &KoanWelcomeHandler::HandleEndWindowDrag);
  add("showThemePicker", &KoanWelcomeHandler::HandleShowThemePicker);
  add("closeThemePicker", &KoanWelcomeHandler::HandleCloseThemePicker);
}

void KoanWelcomeHandler::HandleGetWelcomeData(const base::ListValue& args) {
  AllowJavascript();
  if (args.empty()) {
    return;
  }
  const KoanWelcomeHost* host = GetHost(web_ui());
  if (!host) {
    // Not the first-run screen: the page shows nothing.
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }
  if (host->callbacks().page_ready) {
    host->callbacks().page_ready.Run();
  }
  // A new request (the page reloaded) starts over.
  weak_factory_.InvalidateWeakPtrs();
  callback_id_ = args[0].Clone();
  import_sources_.clear();
  import_sources_loaded_ = false;
  // The browsers to import from first (Chromium's import dialog's list).
  importer_list_ = std::make_unique<ImporterList>();
  importer_list_->DetectSourceProfiles(
      g_browser_process->GetApplicationLocale(),
      /*include_interactive_profiles=*/true,
      base::BindOnce(&KoanWelcomeHandler::OnImportSourcesLoaded,
                     weak_factory_.GetWeakPtr()));
  // On a first run the search engines may still be loading (they wait for
  // the profile's encryption key, which a keyring may hold back).
  engines_loaded_ = {};
  if (TemplateURLService* service = GetTemplateURLService(/*editable=*/false);
      service && !service->loaded()) {
    engines_loaded_ = service->RegisterOnLoadedCallback(base::BindOnce(
        &KoanWelcomeHandler::OnEnginesLoaded, weak_factory_.GetWeakPtr()));
    service->Load();
  }
  data_timeout_.Start(FROM_HERE, kWelcomeDataTimeout,
                      base::BindOnce(&KoanWelcomeHandler::ResolveWelcomeData,
                                     weak_factory_.GetWeakPtr()));
}

void KoanWelcomeHandler::OnImportSourcesLoaded() {
  import_sources_loaded_ = true;
  if (callback_id_) {
    MaybeResolveWelcomeData();
    return;
  }
  // Past the timeout: the page takes the list for its import step.
  FireWebUIListener("import-sources-changed", ImportSourceRows());
}

void KoanWelcomeHandler::OnEnginesLoaded() {
  if (callback_id_) {
    MaybeResolveWelcomeData();
    return;
  }
  FireWebUIListener("engines-changed", EngineData());
}

bool KoanWelcomeHandler::EnginesReady() const {
  const TemplateURLService* service = GetTemplateURLService(/*editable=*/false);
  return !service || service->loaded();
}

void KoanWelcomeHandler::MaybeResolveWelcomeData() {
  if (import_sources_loaded_ && EnginesReady()) {
    ResolveWelcomeData();
  }
}

base::ListValue KoanWelcomeHandler::ImportSourceRows() {
  base::ListValue sources;
  import_sources_.clear();
  if (!importer_list_ || !import_sources_loaded_) {
    return sources;
  }
  for (size_t i = 0; i < importer_list_->count(); ++i) {
    const user_data_importer::SourceProfile& source =
        importer_list_->GetSourceProfileAt(i);
    // One entry per browser profile; the profile under the browser's name,
    // with the browser's app icon when it is installed (Zen's welcome shows
    // each browser's logo).
    const std::string_view bundle_id = importer::BundleIdOf(source);
    const uint16_t items = importer::OneClickItemsOf(source);
    sources.Append(
        base::DictValue()
            .Set("name", source.importer_name)
            .Set("profile", source.profile)
            .Set("icon", bundle_id.empty()
                             ? std::string()
                             : importer::AppIconDataUrl(bundle_id))
            // What its one-click import brings (#648): every item it has,
            // each of which the user may untick.
            .Set("items", ItemRows(items))
            // The welcome picks a Chromium-based browser for the user.
            .Set("chromium", importer::IsChromiumProfileSource(source))
            // A bookmarks file needs its file picked: Chromium's import
            // dialog, after the setup.
            .Set("dialog", source.importer_type ==
                               user_data_importer::TYPE_BOOKMARKS_FILE)
            .Set("keychainNote", ShowsKeychainNote(source, items)));
    import_sources_.push_back(source);
  }
  importer_list_.reset();
  // The browser Koan remembers (koan.import.source): Settings' "Replace with
  // <browser>'s data" and a replace's import are for it (#655).
  if (const std::optional<size_t> saved = importer::FindSavedImportSource(
          profile_->GetPrefs()->GetDict(prefs::kImportSource),
          import_sources_)) {
    sources[*saved].GetDict().Set("saved", true);
  }
  return sources;
}

base::DictValue KoanWelcomeHandler::EngineData() const {
  // In a choice screen region nothing is chosen for the user (the EEA's
  // rules for a choice screen); elsewhere Brave is, until the user picks
  // another. None before the engines load (the step is then skipped, and
  // nothing is chosen until it is known whether it is a choice screen).
  const bool loaded = EnginesReady();
  const bool choice_screen = loaded && IsChoiceScreenRegion();
  return base::DictValue()
      .Set("engines", loaded ? SearchEngines() : base::ListValue())
      .Set("choiceScreen", choice_screen)
      .Set("defaultEngine", loaded && !choice_screen
                                ? base::Value(BraveEngine().id)
                                : base::Value());
}

void KoanWelcomeHandler::ResolveWelcomeData() {
  if (!callback_id_) {
    return;
  }
  data_timeout_.Stop();
  const base::Value callback_id = std::move(*callback_id_);
  callback_id_.reset();

  // After a replace (#655): if its import was shown at an earlier start and
  // is still pending, it didn't finish, and the page offers to restore the
  // previous data.
  // (A copy: setting a pref below may move the source's dictionary.)
  const std::string* saved =
      profile_->GetPrefs()->GetDict(prefs::kImportSource).FindString("name");
  const std::string saved_name = saved ? *saved : std::string();
  bool replace_retry = false;
  if (Mode() == KoanWelcomeMode::kReplaceImport) {
    // Read and set once per run: a reload of the page (or a second request)
    // in the same run is still the import's first try.
    static bool read_this_run = false;
    static bool retry_this_run = false;
    if (!std::exchange(read_this_run, true)) {
      PrefService* prefs = profile_->GetPrefs();
      retry_this_run = prefs->GetBoolean(prefs::kImportReplaceStarted);
      prefs->SetBoolean(prefs::kImportReplaceStarted, true);
    }
    replace_retry = retry_this_run;
  }

  base::ListValue rows;
  const base::DictValue& overrides =
      profile_->GetPrefs()->GetDict(prefs::kShortcuts);
  for (const shortcuts::WelcomeRow& row : shortcuts::WelcomeRows()) {
    const auto side = [](const shortcuts::WelcomeSide& welcome_side) {
      return base::DictValue()
          .Set("keys", welcome_side.keys)
          .Set("label", welcome_side.label);
    };
    rows.Append(base::DictValue()
                    .Set("id", row.id)
                    .Set("title", row.title)
                    .Set("zen", side(row.zen))
                    .Set("chrome", side(row.chrome))
                    .Set("chosen", shortcuts::HasChromeSide(overrides, row.id)
                                       ? "chrome"
                                       : "zen"));
  }

  // The colours step's theme picker, where it can open: its size, for the
  // box it opens over (Zen sizes the box from the panel).
  base::Value theme_picker;
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().theme_picker_size) {
    if (const gfx::Size size = host->callbacks().theme_picker_size.Run();
        !size.IsEmpty()) {
      theme_picker = base::Value(base::DictValue()
                                     .Set("width", size.width())
                                     .Set("height", size.height()));
    }
  }
  ResolveJavascriptCallback(
      callback_id, EngineData()
                       .Set("isMac", static_cast<bool>(BUILDFLAG(IS_MAC)))
                       .Set("mode", ModeName(Mode()))
                       .Set("replaceRetry", replace_retry)
                       // The remembered browser's name, found or not.
                       .Set("savedSourceName", saved_name)
                       .Set("shortcutRows", std::move(rows))
                       .Set("importSources", ImportSourceRows())
                       .Set("themePicker", std::move(theme_picker)));
}

TemplateURLService* KoanWelcomeHandler::GetTemplateURLService(
    bool editable) const {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  // (A policy's engine: there is no step, and Chromium CHECKs a user's pick
  // over it when the engines failed to load.)
  if (!service ||
      (editable && !service->CanDefaultSearchProviderBeModifiedByUser())) {
    return nullptr;
  }
  return service;
}

bool KoanWelcomeHandler::IsChoiceScreenRegion() const {
  regional_capabilities::RegionalCapabilitiesService* regional =
      regional_capabilities::RegionalCapabilitiesServiceFactory::GetForProfile(
          profile_);
  return regional && regional->IsInSearchEngineChoiceScreenRegion();
}

base::ListValue KoanWelcomeHandler::SearchEngines() const {
  base::ListValue engines;
  TemplateURLService* service = GetTemplateURLService(/*editable=*/true);
  if (!service) {
    return engines;
  }
  if (IsChoiceScreenRegion()) {
    // Chromium's own choice screen list, in its order, as it is.
    for (const std::unique_ptr<TemplateURL>& engine :
         service->GetChoiceScreenData()->search_engines()) {
      if (engine->prepopulate_id() > 0) {
        engines.Append(
            EngineRow(engine->prepopulate_id(), engine->short_name()));
      }
    }
    return engines;
  }
  // Brave first, whether or not the region lists it (upstream's setter
  // resolves it from the full list).
  engines.Append(EngineRow(BraveEngine().id, BraveEngine().name));
  for (const TemplateURL* engine : service->GetTemplateURLs()) {
    if (engine->prepopulate_id() <= 0 ||
        engine->prepopulate_id() == BraveEngine().id ||
        engine->type() != TemplateURL::NORMAL ||
        IsExcludedEngine(engine->short_name())) {
      continue;
    }
    engines.Append(EngineRow(engine->prepopulate_id(), engine->short_name()));
  }
  return engines;
}

void KoanWelcomeHandler::HandleSetShortcuts(const base::ListValue& args) {
  // [{row id: "zen" | "chrome"}]: each known row's side.
  if (!GetHost(web_ui()) || args.empty() || !args[0].is_dict()) {
    return;
  }
  base::DictValue overrides =
      profile_->GetPrefs()->GetDict(prefs::kShortcuts).Clone();
  for (const shortcuts::WelcomeRow& row : shortcuts::WelcomeRows()) {
    if (const std::string* side = args[0].GetDict().FindString(row.id);
        side && (*side == "zen" || *side == "chrome")) {
      shortcuts::SetWelcomeSide(overrides, row.id, *side == "chrome");
    }
  }
  profile_->GetPrefs()->SetDict(prefs::kShortcuts, std::move(overrides));
}

void KoanWelcomeHandler::HandleImport(const base::ListValue& args) {
  // [whether Chromium's import dialog opens after the screen, the browser's
  // index in the list]: a bookmarks file (the dialog picks it), or no
  // browser found ("Import from another browser…"); `false` ("Start fresh",
  // the step skipped) opens nothing. A browser is imported right on the
  // step instead (startImport).
  if (args.empty() || !args[0].is_bool()) {
    return;
  }
  if (args.size() > 1 && args[1].is_int() && args[1].GetInt() >= 0 &&
      static_cast<size_t>(args[1].GetInt()) < import_sources_.size() &&
      GetHost(web_ui())) {
    importer::SetPreferredSource(
        import_sources_[static_cast<size_t>(args[1].GetInt())]);
  }
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().import) {
    host->callbacks().import.Run(args[0].GetBool());
  }
}

void KoanWelcomeHandler::HandleStartImport(const base::ListValue& args) {
  // [the browser's index in the list, the items to bring]: everything the
  // browser has unless the user unticked some.
  const KoanWelcomeHost* host = GetHost(web_ui());
  if (!host || args.size() < 2 || !args[0].is_int() || !args[1].is_int() ||
      args[0].GetInt() < 0 ||
      static_cast<size_t>(args[0].GetInt()) >= import_sources_.size()) {
    return;
  }
  // (Never a second import while one runs: the page offers none.)
  if (one_click_ &&
      one_click_->state() == importer::OneClickImport::State::kImporting) {
    return;
  }
  const user_data_importer::SourceProfile& source =
      import_sources_[static_cast<size_t>(args[0].GetInt())];
  const uint16_t items = static_cast<uint16_t>(
      args[1].GetInt() & importer::OneClickItemsOf(source));
  if (!items) {
    return;
  }
  // Settings > Import opens on it from now on.
  importer::SetPreferredSource(source);
  // The import runs here: nothing opens after the screen.
  if (host->callbacks().import) {
    host->callbacks().import.Run(false);
  }
  // (The import tells this handler, which owns it.)
  one_click_ = std::make_unique<importer::OneClickImport>(
      profile_, source, items,
      web_ui()->GetWebContents()->GetTopLevelNativeWindow(),
      // The first run's welcome: Koan's own storage holds nothing of the
      // user's yet, so its site storage comes too, at a restart (#661). (A
      // replace's import has it already, staged with the profile, #655; a
      // setup run again is into a profile the user has been using.)
      /*stage_site_storage=*/Mode() == KoanWelcomeMode::kFirstRun,
      base::BindRepeating(&KoanWelcomeHandler::OnImportChanged,
                          base::Unretained(this)));
  one_click_->Start();
  OnImportChanged();
}

void KoanWelcomeHandler::HandleCancelImport(const base::ListValue& args) {
  // Back while the browser is open: no import. One already running goes on.
  if (one_click_ &&
      one_click_->state() != importer::OneClickImport::State::kImporting &&
      one_click_->state() != importer::OneClickImport::State::kDone) {
    one_click_.reset();
  }
}

void KoanWelcomeHandler::OnImportChanged() {
  // A replace's import (#655): once it has succeeded, the replace is done
  // and the folder it replaced may go at the next start.
  if (Mode() == KoanWelcomeMode::kReplaceImport && !replace_finished_ &&
      one_click_->succeeded()) {
    replace_finished_ = true;
    importer::FinishProfileReplace(profile_);
  }
  // Everything came along: the one-time card offering the rest (#655) is
  // for those who switched before, never after this.
  if (one_click_->succeeded()) {
    profile_->GetPrefs()->SetBoolean(prefs::kImportRestOffered, true);
  }
  if (IsJavascriptAllowed()) {
    FireWebUIListener("import-changed", ImportState());
  }
}

base::DictValue KoanWelcomeHandler::ImportState() const {
  const importer::OneClickImport& import = *one_click_;
  std::string_view state;
  switch (import.state()) {
    case importer::OneClickImport::State::kChecking:
      state = "checking";
      break;
    case importer::OneClickImport::State::kWaitingForQuit:
      state = "waiting";
      break;
    case importer::OneClickImport::State::kImporting:
      state = "importing";
      break;
    case importer::OneClickImport::State::kFinishing:
      state = "finishing";
      break;
    case importer::OneClickImport::State::kDone:
      state = "done";
      break;
  }
  const bool succeeded = import.succeeded();
  // What can't come along, whatever Koan does (#642).
  base::ListValue notes;
  if (succeeded && (import.items() & user_data_importer::COOKIES)) {
    notes.Append(
        u"Sites that tie a sign-in to " + import.source().importer_name +
        u" on this device, and passkeys kept in " +
        import.source().importer_name + u", may ask you to sign in again.");
  }
  return base::DictValue()
      .Set("state", state)
      .Set("browser", import.source().importer_name)
      .Set("items", ItemRows(import.items(), &import))
      .Set("keychainNote", ShowsKeychainNote(import.source(), import.items()))
      .Set("succeeded", succeeded)
      // Its settings brought its default search engine (#647): the search
      // step has nothing to ask.
      .Set("searchImported",
           succeeded && (import.items() & importer::kSettingsImportItem))
      // #661: Koan restarts once, at "Start browsing", to finish.
      .Set("restart",
           succeeded && importer::NeedsRestartToFinishImport(profile_))
      .Set("notes", std::move(notes));
}

void KoanWelcomeHandler::HandleGetDefaultBrowser(const base::ListValue& args) {
  // [callback]: "default", "other" (Koan can be made the default) or
  // "unavailable".
  if (args.empty()) {
    return;
  }
  AllowJavascript();
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartCheckIsDefault(
          base::BindOnce(&KoanWelcomeHandler::ResolveDefaultBrowser,
                         weak_factory_.GetWeakPtr(), args[0].Clone()));
}

void KoanWelcomeHandler::HandleSetDefaultBrowser(const base::ListValue& args) {
  // [callback]: the system's own confirmation (macOS asks), then the state.
  if (args.empty() || !GetHost(web_ui())) {
    return;
  }
  AllowJavascript();
  base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
      ->StartSetAsDefault(
          base::BindOnce(&KoanWelcomeHandler::ResolveDefaultBrowser,
                         weak_factory_.GetWeakPtr(), args[0].Clone()));
}

void KoanWelcomeHandler::ResolveDefaultBrowser(
    base::Value callback_id,
    shell_integration::DefaultWebClientState state) {
  std::string_view result = "unavailable";
  if (state == shell_integration::IS_DEFAULT) {
    result = "default";
  } else if ((state == shell_integration::NOT_DEFAULT ||
              state == shell_integration::OTHER_MODE_IS_DEFAULT) &&
             shell_integration::GetDefaultBrowserSetPermission() !=
                 shell_integration::SET_DEFAULT_NOT_ALLOWED) {
    result = "other";
  }
  ResolveJavascriptCallback(callback_id, base::Value(result));
}

KoanWelcomeMode KoanWelcomeHandler::Mode() {
  const KoanWelcomeHost* host = GetHost(web_ui());
  return host ? host->callbacks().mode : KoanWelcomeMode::kFirstRun;
}

void KoanWelcomeHandler::HandleReplaceWith(const base::ListValue& args) {
  // [the browser's index in the list], after the page's confirmation.
  if (!IsReplaceMode(Mode()) || args.empty() || !args[0].is_int() ||
      args[0].GetInt() < 0 ||
      static_cast<size_t>(args[0].GetInt()) >= import_sources_.size() ||
      replace_source_) {
    return;
  }
  replace_source_ = import_sources_[static_cast<size_t>(args[0].GetInt())];
  FireReplaceState("checking");
  // Its site storage is copied now: the browser must have quit, as for the
  // import ("Quit Helium to continue").
  replace_waiter_ = std::make_unique<importer::SourceQuitWaiter>(
      *replace_source_,
      base::BindOnce(&KoanWelcomeHandler::FireReplaceState,
                     base::Unretained(this), "waiting"),
      base::BindOnce(&KoanWelcomeHandler::StageReplace,
                     base::Unretained(this)));
}

void KoanWelcomeHandler::HandleRestorePrevious(const base::ListValue& args) {
  // Only after a replace, and never while its import runs.
  if (Mode() != KoanWelcomeMode::kReplaceImport || replace_finished_ ||
      (one_click_ &&
       one_click_->state() != importer::OneClickImport::State::kDone)) {
    return;
  }
  // (Once: the page shows it restoring.)
  if (std::exchange(restoring_, true)) {
    return;
  }
  if (IsJavascriptAllowed()) {
    FireWebUIListener("restore-changed", base::Value("restoring"));
  }
  importer::StageProfileRestore(
      profile_, base::BindOnce(&KoanWelcomeHandler::OnRestoreStaged,
                               weak_factory_.GetWeakPtr()));
}

void KoanWelcomeHandler::OnRestoreStaged(bool staged) {
  restoring_ = staged;
  if (IsJavascriptAllowed()) {
    FireWebUIListener("restore-changed",
                      base::Value(staged ? "restarting" : "failed"));
  }
  if (staged) {
    // The next start swaps the previous profile back in.
    importer::RestartToFinishImport();
  }
}

void KoanWelcomeHandler::HandleCancelReplace(const base::ListValue& args) {
  // Only while it waits: once staging, it goes on to the restart.
  if (replace_waiter_) {
    replace_waiter_.reset();
    replace_source_.reset();
  }
}

void KoanWelcomeHandler::StageReplace() {
  // (From the waiter's own callback: it goes once that returns.)
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(replace_waiter_));
  FireReplaceState("staging");
  importer::StageProfileReplace(
      profile_, *replace_source_,
      base::BindOnce(&KoanWelcomeHandler::OnReplaceStaged,
                     weak_factory_.GetWeakPtr()));
}

void KoanWelcomeHandler::OnReplaceStaged(bool staged) {
  if (!staged) {
    replace_source_.reset();
    FireReplaceState("failed");
    return;
  }
  FireReplaceState("restarting");
  // The next start swaps the staged profile in, then imports the rest.
  importer::RestartToFinishImport();
}

void KoanWelcomeHandler::FireReplaceState(std::string_view state) {
  if (IsJavascriptAllowed()) {
    FireWebUIListener("replace-changed", base::Value(state));
  }
}

void KoanWelcomeHandler::HandleSetSearchEngine(const base::ListValue& args) {
  // [the engine's prepopulate id], on the step's Next.
  if (!GetHost(web_ui()) || args.empty() || !args[0].is_int()) {
    return;
  }
  TemplateURLService* service = GetTemplateURLService(/*editable=*/true);
  const int id = args[0].GetInt();
  // Only an engine the page was given.
  if (!service ||
      !std::ranges::any_of(SearchEngines(), [id](const base::Value& engine) {
        return engine.GetDict().FindInt("id") == id;
      })) {
    return;
  }
  // In a choice screen region the step is that choice screen (Chromium's
  // list, nothing preselected): recorded as a choice made, so Chromium's
  // dialog never shows; once, and not over an earlier record, which Chromium
  // doesn't expect from a choice screen. Elsewhere a plain user choice.
  const bool record =
      IsChoiceScreenRegion() &&
      !search_engines::GetChoiceCompletionMetadata(*profile_->GetPrefs())
           .has_value();
  // Upstream's setter: the existing engine, or the region's variant of it
  // from the full prepopulated list (Brave where the region lacks it).
  service->SetUserSelectedDefaultSearchProviderByPrepopulateId(
      id, record ? search_engines::ChoiceMadeLocation::kChoiceScreen
                 : search_engines::ChoiceMadeLocation::kOther);
}

void KoanWelcomeHandler::HandleFinish(const base::ListValue& args) {
  const KoanWelcomeHost* host = GetHost(web_ui());
  if (!host || !host->callbacks().finish) {
    return;
  }
  // #661: what the import staged is applied at the next start, so Koan
  // restarts by itself, once, as the screen closes ("Start browsing").
  const bool restart = one_click_ && one_click_->succeeded() &&
                       importer::NeedsRestartToFinishImport(profile_);
  host->callbacks().finish.Run();
  if (restart) {
    // After the screen has closed (the finish callback's own task).
    importer::RestartToFinishImport();
  }
}

void KoanWelcomeHandler::HandleSkip(const base::ListValue& args) {
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().skip) {
    host->callbacks().skip.Run();
  }
}

void KoanWelcomeHandler::HandleStartWindowDrag(const base::ListValue& args) {
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().window_drag) {
    host->callbacks().window_drag.Run();
  }
}

void KoanWelcomeHandler::HandleEndWindowDrag(const base::ListValue& args) {
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().window_drag_end) {
    host->callbacks().window_drag_end.Run();
  }
}

void KoanWelcomeHandler::HandleShowThemePicker(const base::ListValue& args) {
  // [x, y, width, height]: the colours step's box, in the page.
  if (args.size() != 4 || !std::ranges::all_of(args, [](const base::Value& v) {
        return v.is_int() || v.is_double();
      })) {
    return;
  }
  const auto at = [&args](size_t i) {
    return base::ClampRound<int>(args[i].GetDouble());
  };
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().show_theme_picker) {
    host->callbacks().show_theme_picker.Run(
        gfx::Rect(at(0), at(1), at(2), at(3)));
  }
}

void KoanWelcomeHandler::HandleCloseThemePicker(const base::ListValue& args) {
  if (const KoanWelcomeHost* host = GetHost(web_ui());
      host && host->callbacks().close_theme_picker) {
    host->callbacks().close_theme_picker.Run();
  }
}

}  // namespace koan
