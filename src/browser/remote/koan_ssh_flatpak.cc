// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_flatpak.h"

#include <algorithm>

#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"

namespace koan::remote {

namespace {

// The value of `key` in ssh -G's output ("<key> <value>", one per line, keys
// in lower case), without the line's trailing whitespace; nullopt if absent.
std::optional<std::string_view> DumpValue(std::string_view dump,
                                          std::string_view key) {
  for (std::string_view line : base::SplitStringPiece(
           dump, "\n", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    line = base::TrimWhitespaceASCII(line, base::TRIM_TRAILING);
    if (line.size() > key.size() && line[key.size()] == ' ' &&
        base::EqualsCaseInsensitiveASCII(line.substr(0, key.size()), key)) {
      return base::TrimWhitespaceASCII(line.substr(key.size() + 1),
                                       base::TRIM_LEADING);
    }
  }
  return std::nullopt;
}

}  // namespace

bool FlatpakInfoAllowsSshAgent(std::string_view flatpak_info) {
  // A GKeyFile: "[Group]" lines, then "key=value"; sockets are a list
  // separated (and ended) by ';'.
  bool in_context = false;
  for (std::string_view line :
       base::SplitStringPiece(flatpak_info, "\n", base::TRIM_WHITESPACE,
                              base::SPLIT_WANT_NONEMPTY)) {
    if (line.starts_with('[')) {
      in_context = line == "[Context]";
      continue;
    }
    if (!in_context || !line.starts_with("sockets=")) {
      continue;
    }
    for (std::string_view socket : base::SplitStringPiece(
             line.substr(sizeof("sockets=") - 1), ";", base::TRIM_WHITESPACE,
             base::SPLIT_WANT_NONEMPTY)) {
      if (socket == "ssh-auth") {
        return true;
      }
    }
  }
  return false;
}

std::optional<std::vector<std::string>> KnownHostsFilesFromDump(
    std::string_view dump,
    std::string_view key) {
  const std::optional<std::string_view> value = DumpValue(dump, key);
  if (!value) {
    return std::nullopt;
  }
  std::vector<std::string> files;
  if (*value == "none") {
    return files;
  }
  for (std::string_view piece : base::SplitStringPiece(
           *value, " ", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (piece.starts_with('/') || files.empty()) {
      files.emplace_back(piece);
    } else {
      base::StrAppend(&files.back(), {" ", piece});
    }
  }
  if (files.empty() || std::ranges::any_of(files, [](const std::string& file) {
        return !file.starts_with('/');
      })) {
    return std::nullopt;
  }
  return files;
}

bool KeepsNoKnownHosts(const std::vector<std::string>& user_files) {
  return std::ranges::all_of(
      user_files, [](const std::string& file) { return file == "/dev/null"; });
}

KnownHostsLookup KnownHostsLookupFromKeygenExit(std::optional<int> exit_code) {
  if (exit_code == 0) {
    return KnownHostsLookup::kListed;
  }
  if (exit_code == 1) {
    return KnownHostsLookup::kNotListed;
  }
  return KnownHostsLookup::kUnknown;
}

std::string KnownHostsNameFromDump(std::string_view dump) {
  if (const std::optional<std::string_view> alias =
          DumpValue(dump, "hostkeyalias");
      alias && !alias->empty()) {
    return std::string(*alias);
  }
  const std::optional<std::string_view> host = DumpValue(dump, "hostname");
  if (!host || host->empty()) {
    return std::string();
  }
  const std::optional<std::string_view> port = DumpValue(dump, "port");
  if (!port || *port == "22") {
    return std::string(*host);
  }
  return base::StrCat({"[", *host, "]:", *port});
}

std::string IdentityAgentFromDump(std::string_view dump) {
  return std::string(DumpValue(dump, "identityagent").value_or(""));
}

std::optional<std::string> QuoteSshConfigPath(std::string_view path) {
  if (path.empty() || !path.starts_with('/') ||
      path.find("${") != std::string_view::npos) {
    return std::nullopt;
  }
  std::string quoted = "\"";
  for (char c : path) {
    if (c == '"' || c == '\\' || static_cast<unsigned char>(c) < 0x20 ||
        c == 0x7f) {
      return std::nullopt;
    }
    if (c == '%') {
      quoted += '%';
    }
    quoted += c;
  }
  quoted += '"';
  return quoted;
}

std::optional<std::string> SandboxKnownHostsOption(
    const base::FilePath& koan_file,
    const std::vector<std::string>& user_files,
    bool user_files_know_host) {
  std::vector<std::string> files;
  if (!user_files_know_host) {
    files.push_back(koan_file.value());
  }
  files.insert(files.end(), user_files.begin(), user_files.end());
  if (files.empty()) {
    return std::nullopt;
  }
  std::string option = "UserKnownHostsFile=";
  for (size_t i = 0; i < files.size(); ++i) {
    const std::optional<std::string> quoted = QuoteSshConfigPath(files[i]);
    if (!quoted) {
      return std::nullopt;
    }
    if (i > 0) {
      option += ' ';
    }
    option += *quoted;
  }
  return option;
}

}  // namespace koan::remote
