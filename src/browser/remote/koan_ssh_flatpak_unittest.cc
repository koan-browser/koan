// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_flatpak.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::remote {
namespace {

using ::testing::ElementsAre;

// /.flatpak-info as Flatpak 1.18 writes it (shortened).
constexpr char kInfoWithAgent[] =
    "[Application]\n"
    "name=dev.koan.Koan\n"
    "runtime=runtime/org.freedesktop.Platform/x86_64/25.08\n"
    "\n"
    "[Instance]\n"
    "flatpak-version=1.18.0\n"
    "\n"
    "[Context]\n"
    "shared=network;ipc;\n"
    "sockets=x11;wayland;pulseaudio;ssh-auth;cups;pcsc;\n"
    "filesystems=~/.ssh/config:ro;~/.ssh/known_hosts:ro;xdg-download;\n";

TEST(KoanSshFlatpakTest, ReadsTheAgentSocketPermission) {
  EXPECT_TRUE(FlatpakInfoAllowsSshAgent(kInfoWithAgent));
  EXPECT_TRUE(FlatpakInfoAllowsSshAgent("[Context]\nsockets=ssh-auth;\n"));
  // The manifest without it, or an override that took it away.
  EXPECT_FALSE(FlatpakInfoAllowsSshAgent(
      "[Context]\nsockets=x11;wayland;pulseaudio;cups;pcsc;\n"));
  EXPECT_FALSE(FlatpakInfoAllowsSshAgent("[Context]\nshared=network;\n"));
  EXPECT_FALSE(FlatpakInfoAllowsSshAgent(""));
  // Only [Context] counts, and only the whole name.
  EXPECT_FALSE(FlatpakInfoAllowsSshAgent(
      "[Environment]\nsockets=ssh-auth;\n[Context]\nsockets=x11;\n"));
  EXPECT_FALSE(FlatpakInfoAllowsSshAgent("[Context]\nsockets=ssh-auth2;\n"));
  EXPECT_FALSE(FlatpakInfoAllowsSshAgent("[Context]\nfilesystems=ssh-auth;\n"));
}

std::optional<std::vector<std::string>> UserKnownHostsFilesFromDump(
    std::string_view dump) {
  return KnownHostsFilesFromDump(dump, "userknownhostsfile");
}

// ssh -G output of OpenSSH 10.6p2 (org.freedesktop.Platform 25.08), checked
// on 2026-12-09.
TEST(KoanSshFlatpakTest, ReadsTheUserKnownHostsFiles) {
  EXPECT_THAT(
      *UserKnownHostsFilesFromDump(
          "user me\n"
          "userknownhostsfile /home/me/.ssh/known_hosts "
          "/home/me/.ssh/known_hosts2\n"
          "globalknownhostsfile /etc/ssh_known_hosts\n"),
      ElementsAre("/home/me/.ssh/known_hosts", "/home/me/.ssh/known_hosts2"));
  EXPECT_TRUE(
      UserKnownHostsFilesFromDump("userknownhostsfile none\n")->empty());
  EXPECT_FALSE(UserKnownHostsFilesFromDump("user me\n"));
  // A path with a space comes out in pieces; they are joined again.
  EXPECT_THAT(*UserKnownHostsFilesFromDump(
                  "userknownhostsfile /home/Jo Doe/.ssh/known_hosts /c/y\r\n"),
              ElementsAre("/home/Jo Doe/.ssh/known_hosts", "/c/y"));
  // Something that isn't an absolute path isn't guessed at.
  EXPECT_FALSE(UserKnownHostsFilesFromDump("userknownhostsfile known_hosts\n"));
  // globalknownhostsfile is another key, which ssh reads too.
  EXPECT_FALSE(UserKnownHostsFilesFromDump("globalknownhostsfile /etc/k\n"));
  EXPECT_THAT(
      *KnownHostsFilesFromDump("userknownhostsfile /home/me/.ssh/known_hosts\n"
                               "globalknownhostsfile /etc/ssh/ssh_known_hosts "
                               "/etc/ssh/ssh_known_hosts2\n",
                               "globalknownhostsfile"),
      ElementsAre("/etc/ssh/ssh_known_hosts", "/etc/ssh/ssh_known_hosts2"));
}

// "UserKnownHostsFile none" and "/dev/null" (ssh -G of OpenSSH 10.4 prints
// "none" and "/dev/null") keep no keys, and Koan keeps none either.
TEST(KoanSshFlatpakTest, KnowsListsThatKeepNoKeys) {
  EXPECT_TRUE(KeepsNoKnownHosts(
      *UserKnownHostsFilesFromDump("userknownhostsfile none\n")));
  EXPECT_TRUE(KeepsNoKnownHosts(
      *UserKnownHostsFilesFromDump("userknownhostsfile /dev/null\n")));
  EXPECT_TRUE(KeepsNoKnownHosts({"/dev/null", "/dev/null"}));
  EXPECT_FALSE(KeepsNoKnownHosts({"/dev/null", "/home/me/.ssh/known_hosts"}));
  EXPECT_FALSE(KeepsNoKnownHosts({"/home/me/.ssh/known_hosts"}));
}

// ssh-keygen -F exits 0 for a listed name, 1 for none, 255 for a file it
// can't read (OpenSSH 10.4, 2026-12-10). Only 1 lets Koan's file be read
// first.
TEST(KoanSshFlatpakTest, OnlyANotListedAnswerCounts) {
  EXPECT_EQ(KnownHostsLookupFromKeygenExit(0), KnownHostsLookup::kListed);
  EXPECT_EQ(KnownHostsLookupFromKeygenExit(1), KnownHostsLookup::kNotListed);
  for (std::optional<int> other :
       {std::optional<int>(255), std::optional<int>(2), std::optional<int>(127),
        std::optional<int>()}) {
    EXPECT_EQ(KnownHostsLookupFromKeygenExit(other), KnownHostsLookup::kUnknown)
        << other.value_or(-1);
  }
}

TEST(KoanSshFlatpakTest, NamesTheHostAsKnownHostsDoes) {
  EXPECT_EQ(KnownHostsNameFromDump("hostname box.example\nport 22\n"),
            "box.example");
  EXPECT_EQ(KnownHostsNameFromDump("port 2222\nhostname 127.0.0.1\n"),
            "[127.0.0.1]:2222");
  EXPECT_EQ(KnownHostsNameFromDump("hostname ::1\nport 2222\n"), "[::1]:2222");
  EXPECT_EQ(KnownHostsNameFromDump(
                "hostname box.example\nport 2222\nhostkeyalias foo\n"),
            "foo");
  EXPECT_EQ(KnownHostsNameFromDump("user me\n"), "");
}

TEST(KoanSshFlatpakTest, ReadsTheIdentityAgent) {
  EXPECT_EQ(IdentityAgentFromDump("user me\n"), "");
  EXPECT_EQ(IdentityAgentFromDump("identityagent SSH_AUTH_SOCK\n"),
            "SSH_AUTH_SOCK");
  EXPECT_EQ(IdentityAgentFromDump("identityagent none\n"), "none");
  EXPECT_EQ(
      IdentityAgentFromDump("identityagent /home/me/.1password/agent.sock\n"),
      "/home/me/.1password/agent.sock");
}

TEST(KoanSshFlatpakTest, QuotesPathsForSsh) {
  EXPECT_EQ(*QuoteSshConfigPath("/home/me/.ssh/known_hosts"),
            "\"/home/me/.ssh/known_hosts\"");
  EXPECT_EQ(*QuoteSshConfigPath("/home/Jo Doe/k"), "\"/home/Jo Doe/k\"");
  // ssh expands %-tokens in these paths.
  EXPECT_EQ(*QuoteSshConfigPath("/home/100%/k"), "\"/home/100%%/k\"");
  EXPECT_FALSE(QuoteSshConfigPath(""));
  EXPECT_FALSE(QuoteSshConfigPath("~/.ssh/known_hosts"));
  EXPECT_FALSE(QuoteSshConfigPath("k"));
  EXPECT_FALSE(QuoteSshConfigPath("/a\"b"));
  EXPECT_FALSE(QuoteSshConfigPath("/a\\b"));
  EXPECT_FALSE(QuoteSshConfigPath("/a\nb"));
  // ssh expands ${VARIABLE} in these paths.
  EXPECT_FALSE(QuoteSshConfigPath("/home/me/${HOME}/k"));
  EXPECT_EQ(*QuoteSshConfigPath("/home/me/$x/k"), "\"/home/me/$x/k\"");
}

TEST(KoanSshFlatpakTest, KoansFileComesFirstOnlyForHostsTheUserDoesntList) {
  const base::FilePath koan(
      "/home/me/.var/app/dev.koan.Koan/config/koan/"
      "KoanSsh/known_hosts");
  const std::vector<std::string> user = {"/home/me/.ssh/known_hosts",
                                         "/home/me/.ssh/known_hosts2"};
  // Unknown to the user's files: a trusted key is written to Koan's file,
  // and ssh still reads the user's.
  EXPECT_EQ(*SandboxKnownHostsOption(koan, user, false),
            "UserKnownHostsFile=\"/home/me/.var/app/dev.koan.Koan/config/koan/"
            "KoanSsh/known_hosts\" \"/home/me/.ssh/known_hosts\" "
            "\"/home/me/.ssh/known_hosts2\"");
  // Listed by them: they decide alone, so a key Koan's file holds can't
  // stand against theirs.
  EXPECT_EQ(*SandboxKnownHostsOption(koan, user, true),
            "UserKnownHostsFile=\"/home/me/.ssh/known_hosts\" "
            "\"/home/me/.ssh/known_hosts2\"");
  // "UserKnownHostsFile none": Koan's file only.
  EXPECT_EQ(*SandboxKnownHostsOption(koan, {}, false),
            "UserKnownHostsFile=\"/home/me/.var/app/dev.koan.Koan/config/koan/"
            "KoanSsh/known_hosts\"");
  EXPECT_FALSE(SandboxKnownHostsOption(koan, {}, true));
  // A path that can't be quoted makes no option at all.
  EXPECT_FALSE(SandboxKnownHostsOption(koan, {"/a\"b"}, false));
  EXPECT_FALSE(
      SandboxKnownHostsOption(base::FilePath("relative"), user, false));
}

}  // namespace
}  // namespace koan::remote
