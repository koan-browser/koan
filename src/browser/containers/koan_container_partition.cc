// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_container_partition.h"

#include <iterator>
#include <memory>
#include <utility>

#include "base/check.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/supports_user_data.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/containers/koan_agent_access.h"
#include "koan/browser/containers/koan_agent_processes.h"
#include "url/gurl.h"

namespace koan::containers {

namespace {

constexpr size_t kMinIdLength = 2;
constexpr size_t kMaxIdLength = 40;
constexpr size_t kRandomLetters = 26;
constexpr char kThrowawayMarker = 't';
constexpr char kSavedMarker = 's';
constexpr std::string_view kAgentSessionPrefix = "agent:";
constexpr std::string_view kUserSessionPrefix = "user:";
// The mark SetAgentLeased() puts on a user's tab while an agent leases it.
const int kAgentLeasedKey = 0;
// The mark SetAgentTab() puts on an agent's own tab in the user's partition.
const int kAgentTabKey = 0;
// SetUserContainerCheck()'s. Set once, on the UI thread, before tabs restore.
UserContainerCheck g_user_container_check = nullptr;

class AgentTabMark : public base::SupportsUserData::Data {
 public:
  explicit AgentTabMark(ContainerId task) : task_(std::move(task)) {}
  const ContainerId& task() const { return task_; }

 private:
  const ContainerId task_;
};

const AgentTabMark* MarkOf(const content::WebContents* contents) {
  return static_cast<const AgentTabMark*>(contents->GetUserData(&kAgentTabKey));
}

std::string_view DomainPrefix(ContainerKind kind) {
  return kind == ContainerKind::kAgent ? kAgentPartitionDomainPrefix
                                       : kUserPartitionDomainPrefix;
}

const content::StoragePartitionConfig& ConfigOf(
    const content::WebContents* contents) {
  const content::RenderFrameHost* frame = contents->GetPrimaryMainFrame();
  const content::StoragePartitionConfig& config =
      frame->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig();
  if (!config.is_default()) {
    return config;
  }
  // A frame whose site is unassigned (about:blank in a container's
  // BrowsingInstance, CreateSiteInstance()) has the default principal, yet
  // its process, where its storage goes, is in the container's partition.
  return frame->GetProcess()->GetStoragePartition()->GetConfig();
}

// Any container, and any domain that only looks like an agent's (fails
// closed).
bool IsContainerConfig(const content::StoragePartitionConfig& config) {
  return ContainerFromPartitionConfig(config).has_value() ||
         IsAgentPartition(config);
}

}  // namespace

bool IsValidContainerId(std::string_view id) {
  if (id.size() < kMinIdLength || id.size() > kMaxIdLength) {
    return false;
  }
  if (id.front() != kThrowawayMarker && id.front() != kSavedMarker) {
    return false;
  }
  for (char c : id) {
    if (!base::IsAsciiLower(c)) {
      return false;
    }
  }
  return true;
}

std::string NewContainerId(bool persistent) {
  std::string id(1, persistent ? kSavedMarker : kThrowawayMarker);
  for (size_t i = 0; i < kRandomLetters; ++i) {
    id.push_back(static_cast<char>('a' + base::RandGenerator(26)));
  }
  return id;
}

content::StoragePartitionConfig PartitionConfigFor(
    content::BrowserContext* context,
    const ContainerId& container) {
  CHECK(IsValidContainerId(container.id));
  return content::StoragePartitionConfig::Create(
      context, base::StrCat({DomainPrefix(container.kind), container.id}),
      /*partition_name=*/std::string_view(),
      /*in_memory=*/!container.persistent());
}

std::optional<ContainerId> ContainerFromPartitionConfig(
    const content::StoragePartitionConfig& config) {
  if (config.is_default() || !config.partition_name().empty()) {
    return std::nullopt;
  }
  std::string_view domain = config.partition_domain();
  ContainerKind kind;
  // "koanagent" isn't a prefix of "koanuser" or the other way round.
  if (base::StartsWith(domain, kAgentPartitionDomainPrefix)) {
    kind = ContainerKind::kAgent;
    domain.remove_prefix(std::size(kAgentPartitionDomainPrefix) - 1);
  } else if (base::StartsWith(domain, kUserPartitionDomainPrefix)) {
    kind = ContainerKind::kUser;
    domain.remove_prefix(std::size(kUserPartitionDomainPrefix) - 1);
  } else {
    return std::nullopt;
  }
  if (!IsValidContainerId(domain)) {
    return std::nullopt;
  }
  ContainerId container{.kind = kind, .id = std::string(domain)};
  // A throwaway container on disk isn't one Koan made. (An off-the-record
  // profile makes every partition in memory, saved ones too.)
  if (!container.persistent() && !config.in_memory()) {
    return std::nullopt;
  }
  return container;
}

bool IsAgentPartition(const content::StoragePartitionConfig& config) {
  return IsAgentPartitionDomain(config.partition_domain());
}

bool IsAgentProcess(content::RenderProcessHost* process) {
  return process &&
         IsAgentPartition(process->GetStoragePartition()->GetConfig());
}

std::optional<bool> PermissionBlockedInContainer(
    content::RenderProcessHost* process,
    bool notifications) {
  if (!process) {
    return std::nullopt;
  }
  const content::StoragePartitionConfig& config =
      process->GetStoragePartition()->GetConfig();
  if (IsAgentPartition(config)) {
    return true;
  }
  const std::optional<ContainerId> container =
      ContainerFromPartitionConfig(config);
  if (notifications && container && container->kind == ContainerKind::kUser) {
    return false;
  }
  return std::nullopt;
}

bool IsAgentFrame(content::RenderFrameHost* frame) {
  return frame && IsAgentPartition(frame->GetSiteInstance()
                                       ->GetSecurityPrincipal()
                                       .GetStoragePartitionConfig());
}

bool IsAgentContents(const content::WebContents* contents) {
  return IsAgentTab(contents) ||
         (contents && contents->GetUserData(&kAgentLeasedKey));
}

bool IsAgentTab(const content::WebContents* contents) {
  return contents && (IsAgentPartition(ConfigOf(contents)) || MarkOf(contents));
}

scoped_refptr<content::SiteInstance> CreateAgentProcessSiteInstance(
    content::BrowserContext* context) {
  scoped_refptr<content::SiteInstance> site_instance =
      content::SiteInstance::Create(context);
  MarkAgentBrowsingInstance(
      site_instance->GetBrowsingInstanceId().GetUnsafeValue(),
      AgentMay(context, AgentCapability::kExtensions)
          ? kAgentGroupWithExtensions
          : kAgentGroupWithoutExtensions);
  return site_instance;
}

bool HasAgentProcesses(const content::WebContents* contents) {
  return contents && IsAgentBrowsingInstance(contents->GetPrimaryMainFrame()
                                                 ->GetSiteInstance()
                                                 ->GetBrowsingInstanceId()
                                                 .GetUnsafeValue());
}

bool HasAgentProcessesWithoutExtensions(const content::WebContents* contents) {
  return contents &&
         DisallowsWorkersInBrowsingInstance(contents->GetPrimaryMainFrame()
                                                ->GetSiteInstance()
                                                ->GetBrowsingInstanceId()
                                                .GetUnsafeValue());
}

bool IsAgentTabProcess(content::RenderProcessHost* process) {
  return process && IsAgentProcessId(process->GetDeprecatedID());
}

bool IsAgentTabProcessWithoutExtensions(content::RenderProcessHost* process) {
  return process && AgentGroupOfProcess(process->GetDeprecatedID()) ==
                        kAgentGroupWithoutExtensions;
}

scoped_refptr<content::SiteInstance> SiteInstanceForAgentProcessTab(
    content::SiteInstance* source) {
  if (!source || !IsAgentBrowsingInstance(
                     source->GetBrowsingInstanceId().GetUnsafeValue())) {
    return nullptr;
  }
  return CreateAgentProcessSiteInstance(source->GetBrowserContext());
}

bool IsAgentTabFrame(content::RenderFrameHost* frame) {
  return IsAgentFrame(frame) ||
         (frame &&
          IsAgentTab(content::WebContents::FromRenderFrameHost(frame)));
}

void SetAgentTab(content::WebContents* contents, const ContainerId& task) {
  CHECK_EQ(task.kind, ContainerKind::kAgent);
  // Only a tab in the user's partition: a container's tab is its
  // container's.
  if (!contents || IsContainerContents(contents) || MarkOf(contents)) {
    return;
  }
  contents->SetUserData(&kAgentTabKey, std::make_unique<AgentTabMark>(task));
}

void SetAgentLeased(content::WebContents* contents, bool leased) {
  if (!contents) {
    return;
  }
  if (leased) {
    contents->SetUserData(&kAgentLeasedKey,
                          std::make_unique<base::SupportsUserData::Data>());
  } else {
    contents->RemoveUserData(&kAgentLeasedKey);
  }
}

bool IsContainerFrame(content::RenderFrameHost* frame) {
  return frame && IsContainerSiteInstance(frame->GetSiteInstance());
}

bool IsContainerContents(const content::WebContents* contents) {
  return contents && IsContainerConfig(ConfigOf(contents));
}

bool IsContainerSiteInstance(content::SiteInstance* site_instance) {
  return site_instance &&
         IsContainerConfig(
             site_instance->GetSecurityPrincipal().GetStoragePartitionConfig());
}

std::optional<ContainerId> ContainerOf(const content::WebContents* contents) {
  if (!contents) {
    return std::nullopt;
  }
  if (const AgentTabMark* mark = MarkOf(contents)) {
    return mark->task();
  }
  return ContainerFromPartitionConfig(ConfigOf(contents));
}

std::string Serialize(const ContainerId& container) {
  return base::StrCat({container.kind == ContainerKind::kAgent
                           ? kAgentSessionPrefix
                           : kUserSessionPrefix,
                       container.id});
}

std::optional<ContainerId> Parse(std::string_view text) {
  ContainerKind kind;
  if (base::StartsWith(text, kAgentSessionPrefix)) {
    kind = ContainerKind::kAgent;
    text.remove_prefix(kAgentSessionPrefix.size());
  } else if (base::StartsWith(text, kUserSessionPrefix)) {
    kind = ContainerKind::kUser;
    text.remove_prefix(kUserSessionPrefix.size());
  } else {
    return std::nullopt;
  }
  if (!IsValidContainerId(text)) {
    return std::nullopt;
  }
  return ContainerId{.kind = kind, .id = std::string(text)};
}

scoped_refptr<content::SiteInstance> CreateSiteInstance(
    content::BrowserContext* context,
    const ContainerId& container,
    const GURL& url) {
  return content::SiteInstance::CreateForFixedStoragePartition(
      context, url, PartitionConfigFor(context, container));
}

scoped_refptr<content::SiteInstance> SiteInstanceForNewTab(
    content::BrowserContext* context,
    content::SiteInstance* source,
    const GURL& url) {
  if (!source || source->GetBrowserContext() != context) {
    return nullptr;
  }
  const content::StoragePartitionConfig& config =
      source->GetSecurityPrincipal().GetStoragePartitionConfig();
  if (!IsContainerConfig(config)) {
    return nullptr;
  }
  return content::SiteInstance::CreateForFixedStoragePartition(context, url,
                                                               config);
}

std::unique_ptr<content::WebContents> InheritAgentTab(
    const content::WebContents* source,
    std::unique_ptr<content::WebContents> contents) {
  if (const AgentTabMark* mark = source ? MarkOf(source) : nullptr) {
    SetAgentTab(contents.get(), mark->task());
  }
  return contents;
}

scoped_refptr<content::SiteInstance> SiteInstanceForReplacement(
    content::WebContents* old_contents) {
  if (HasAgentProcesses(old_contents)) {
    return CreateAgentProcessSiteInstance(old_contents->GetBrowserContext());
  }
  const content::StoragePartitionConfig& config = ConfigOf(old_contents);
  if (!IsContainerConfig(config)) {
    return nullptr;
  }
  return content::SiteInstance::CreateForFixedStoragePartition(
      old_contents->GetBrowserContext(), GURL(), config);
}

scoped_refptr<content::SiteInstance> SiteInstanceForRestoredTab(
    content::BrowserContext* context,
    const std::map<std::string, std::string>& extra_data) {
  auto it = extra_data.find(kContainerSessionKey);
  if (!context || context->IsOffTheRecord() || it == extra_data.end()) {
    return nullptr;
  }
  const std::optional<ContainerId> container = Parse(it->second);
  if (!container || container->kind != ContainerKind::kUser ||
      !container->persistent() ||
      (g_user_container_check &&
       !g_user_container_check(context, *container))) {
    return nullptr;
  }
  return CreateSiteInstance(context, *container, GURL());
}

void SetUserContainerCheck(UserContainerCheck check) {
  g_user_container_check = check;
}

bool AllowsPrerender(const content::WebContents& contents) {
  return !IsContainerContents(&contents) && !HasAgentProcesses(&contents);
}

base::FilePath AgentDownloadDirectory(const base::FilePath& download_dir) {
  return download_dir.Append(FILE_PATH_LITERAL("Koan Agent"));
}

}  // namespace koan::containers
