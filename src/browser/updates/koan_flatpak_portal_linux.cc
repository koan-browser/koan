// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include <unistd.h>

#include <string_view>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "components/dbus/thread_linux/dbus_thread_linux.h"
#include "dbus/bus.h"
#include "dbus/message.h"
#include "dbus/object_path.h"
#include "dbus/object_proxy.h"
#include "koan/browser/updates/koan_flatpak_portal.h"

namespace koan::updates {

namespace {

// org.freedesktop.portal.Flatpak.xml (flatpak/data).
constexpr char kService[] = "org.freedesktop.portal.Flatpak";
constexpr char kPath[] = "/org/freedesktop/portal/Flatpak";
constexpr char kInterface[] = "org.freedesktop.portal.Flatpak";
constexpr char kMonitorInterface[] =
    "org.freedesktop.portal.Flatpak.UpdateMonitor";

void AppendEmptyVardict(dbus::MessageWriter& writer) {
  dbus::MessageWriter dict(nullptr);
  writer.OpenArray("{sv}", &dict);
  writer.CloseContainer(&dict);
}

// A GLib bytestring ("ay" with the trailing NUL), as the portal reads cwd and
// argv.
void AppendBytestring(dbus::MessageWriter& writer, std::string_view text) {
  std::string bytes(text);
  bytes.push_back('\0');
  writer.AppendArrayOfBytes(base::as_byte_span(bytes));
}

// Calls `visit(key, variant)` for each entry of an a{sv}. False if `reader`
// isn't at one.
template <typename Visit>
bool ReadVardict(dbus::MessageReader& reader, Visit visit) {
  dbus::MessageReader dict(nullptr);
  if (!reader.PopArray(&dict)) {
    return false;
  }
  while (dict.HasMoreData()) {
    dbus::MessageReader entry(nullptr);
    std::string key;
    dbus::MessageReader value(nullptr);
    if (!dict.PopDictEntry(&entry) || !entry.PopString(&key) ||
        !entry.PopVariant(&value)) {
      return false;
    }
    visit(key, value);
  }
  return true;
}

std::string Describe(dbus::ErrorResponse* error) {
  if (!error) {
    return "no response";
  }
  std::string message;
  dbus::MessageReader(error).PopString(&message);
  return error->GetErrorName() + ": " + message;
}

class FlatpakPortalLinux : public FlatpakPortal {
 public:
  FlatpakPortalLinux()
      : bus_(dbus_thread_linux::GetSharedSessionBus()),
        portal_(bus_->GetObjectProxy(kService, dbus::ObjectPath(kPath))) {}
  FlatpakPortalLinux(const FlatpakPortalLinux&) = delete;
  FlatpakPortalLinux& operator=(const FlatpakPortalLinux&) = delete;
  ~FlatpakPortalLinux() override = default;

  // FlatpakPortal:
  void CreateUpdateMonitor(ReportCallback on_report,
                           ProgressCallback on_progress,
                           DoneCallback done) override {
    on_report_ = std::move(on_report);
    on_progress_ = std::move(on_progress);
    dbus::MethodCall call(kInterface, "CreateUpdateMonitor");
    dbus::MessageWriter writer(&call);
    AppendEmptyVardict(writer);
    portal_->CallMethodWithErrorResponse(
        &call, dbus::ObjectProxy::TIMEOUT_USE_DEFAULT,
        base::BindOnce(&FlatpakPortalLinux::OnMonitorCreated,
                       weak_factory_.GetWeakPtr(), std::move(done)));
  }

  void Update(DoneCallback done) override {
    if (!monitor_) {
      std::move(done).Run(false);
      return;
    }
    dbus::MethodCall call(kMonitorInterface, "Update");
    dbus::MessageWriter writer(&call);
    // No parent window: the portal's question ("Update Koan?") is a dialog
    // of its own.
    writer.AppendString("");
    AppendEmptyVardict(writer);
    monitor_->CallMethodWithErrorResponse(
        &call, dbus::ObjectProxy::TIMEOUT_USE_DEFAULT,
        base::BindOnce(&FlatpakPortalLinux::OnCallDone, std::string("Update"),
                       std::move(done)));
  }

  void SpawnInLatestVersion(
      const std::vector<std::string>& argv,
      const std::vector<std::pair<std::string, std::string>>& environment,
      base::ScopedFD fd,
      DoneCallback done) override {
    dbus::MethodCall call(kInterface, "Spawn");
    dbus::MessageWriter writer(&call);
    // No working directory: the portal's default.
    AppendBytestring(writer, "");
    dbus::MessageWriter args(nullptr);
    writer.OpenArray("ay", &args);
    for (const std::string& arg : argv) {
      AppendBytestring(args, arg);
    }
    writer.CloseContainer(&args);
    dbus::MessageWriter fds(nullptr);
    writer.OpenArray("{uh}", &fds);
    dbus::MessageWriter fd_entry(nullptr);
    fds.OpenDictEntry(&fd_entry);
    fd_entry.AppendUint32(kRelaunchFd);
    // Duplicated into the message: `fd` is closed when this returns.
    fd_entry.AppendFileDescriptor(fd.get());
    fds.CloseContainer(&fd_entry);
    writer.CloseContainer(&fds);
    dbus::MessageWriter envs(nullptr);
    writer.OpenArray("{ss}", &envs);
    for (const auto& [name, value] : environment) {
      dbus::MessageWriter entry(nullptr);
      envs.OpenDictEntry(&entry);
      entry.AppendString(name);
      entry.AppendString(value);
      envs.CloseContainer(&entry);
    }
    writer.CloseContainer(&envs);
    writer.AppendUint32(kSpawnLatestVersion);
    AppendEmptyVardict(writer);
    portal_->CallMethodWithErrorResponse(
        &call, dbus::ObjectProxy::TIMEOUT_USE_DEFAULT,
        base::BindOnce(&FlatpakPortalLinux::OnCallDone, std::string("Spawn"),
                       std::move(done)));
  }

 private:
  static void OnCallDone(const std::string& method,
                         DoneCallback done,
                         dbus::Response* response,
                         dbus::ErrorResponse* error) {
    if (!response) {
      LOG(ERROR) << "Flatpak portal " << method << ": " << Describe(error);
    }
    std::move(done).Run(response != nullptr);
  }

  void OnMonitorCreated(DoneCallback done,
                        dbus::Response* response,
                        dbus::ErrorResponse* error) {
    dbus::ObjectPath path;
    if (!response || !dbus::MessageReader(response).PopObjectPath(&path) ||
        !path.IsValid()) {
      LOG(WARNING) << "No Flatpak update monitor: " << Describe(error);
      std::move(done).Run(false);
      return;
    }
    monitor_ = bus_->GetObjectProxy(kService, path);
    monitor_->ConnectToSignal(
        kMonitorInterface, "UpdateAvailable",
        base::BindRepeating(&FlatpakPortalLinux::OnUpdateAvailable,
                            weak_factory_.GetWeakPtr()),
        base::BindOnce(&FlatpakPortalLinux::OnSignalConnected));
    monitor_->ConnectToSignal(
        kMonitorInterface, "Progress",
        base::BindRepeating(&FlatpakPortalLinux::OnProgress,
                            weak_factory_.GetWeakPtr()),
        base::BindOnce(&FlatpakPortalLinux::OnSignalConnected));
    std::move(done).Run(true);
  }

  static void OnSignalConnected(const std::string& interface,
                                const std::string& signal,
                                bool ok) {
    if (!ok) {
      LOG(ERROR) << "Couldn't connect to " << interface << "." << signal;
    }
  }

  void OnUpdateAvailable(dbus::Signal* signal) {
    PortalCommits commits;
    dbus::MessageReader reader(signal);
    const bool ok = ReadVardict(
        reader, [&](const std::string& key, dbus::MessageReader& value) {
          std::string* field = key == "running-commit"  ? &commits.running
                               : key == "local-commit"  ? &commits.installed
                               : key == "remote-commit" ? &commits.remote
                                                        : nullptr;
          if (field && value.GetDataType() == dbus::Message::STRING) {
            value.PopString(field);
          }
        });
    if (!ok) {
      LOG(WARNING) << "Ignoring a malformed UpdateAvailable";
      return;
    }
    on_report_.Run(commits);
  }

  void OnProgress(dbus::Signal* signal) {
    PortalProgress progress;
    dbus::MessageReader reader(signal);
    const bool ok = ReadVardict(
        reader, [&](const std::string& key, dbus::MessageReader& value) {
          uint32_t* number = key == "status"     ? &progress.status
                             : key == "op"       ? &progress.op
                             : key == "n_ops"    ? &progress.n_ops
                             : key == "progress" ? &progress.progress
                                                 : nullptr;
          std::string* text = key == "error"           ? &progress.error
                              : key == "error_message" ? &progress.error_message
                                                       : nullptr;
          if (number && value.GetDataType() == dbus::Message::UINT32) {
            value.PopUint32(number);
          } else if (text && value.GetDataType() == dbus::Message::STRING) {
            value.PopString(text);
          }
        });
    if (!ok) {
      LOG(WARNING) << "Ignoring a malformed Progress";
      return;
    }
    on_progress_.Run(progress);
  }

  const scoped_refptr<dbus::Bus> bus_;
  // Owned by `bus_`.
  const raw_ptr<dbus::ObjectProxy> portal_;
  raw_ptr<dbus::ObjectProxy> monitor_ = nullptr;
  ReportCallback on_report_;
  ProgressCallback on_progress_;
  base::WeakPtrFactory<FlatpakPortalLinux> weak_factory_{this};
};

}  // namespace

std::unique_ptr<FlatpakPortal> CreateFlatpakPortal() {
  // Every Flatpak sandbox has it; a program outside one does not.
  if (access("/.flatpak-info", F_OK) != 0) {
    return nullptr;
  }
  return std::make_unique<FlatpakPortalLinux>();
}

}  // namespace koan::updates
