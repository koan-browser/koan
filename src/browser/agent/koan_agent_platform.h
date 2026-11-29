// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_AGENT_KOAN_AGENT_PLATFORM_H_
#define KOAN_BROWSER_AGENT_KOAN_AGENT_PLATFORM_H_

#include "build/build_config.h"

// How agent control names the machine it runs on, in the words the user and
// the agents read (settings, the CLI's help and guide, errors): "this Mac" on
// the Mac, as before; "this computer" on Linux (issue #489). And whether the
// browser runs in a Flatpak, which changes what it can reach.
namespace koan::agent {

#if BUILDFLAG(IS_MAC)
inline constexpr char kThisMachine[] = "this Mac";
inline constexpr char kTheMachineThatRunsKoan[] = "the Mac that runs Koan";
// When the agent's keep-alives are cut short (Koan.lowPower).
inline constexpr char kLowPowerState[] = "on battery in Low Power Mode";
inline constexpr char kLowPowerRemedy[] = "plug in";
#else
inline constexpr char kThisMachine[] = "this computer";
inline constexpr char kTheMachineThatRunsKoan[] = "the computer that runs Koan";
// Chromium's Linux power monitor reports the desktop's power saver profile
// as battery power (koan_agent_lease.cc, IsLowPowerModeEnabled()).
inline constexpr char kLowPowerState[] = "in power saver mode";
inline constexpr char kLowPowerRemedy[] = "leave power saver mode";
#endif

// Whether this process runs in a Flatpak sandbox (it has /.flatpak-info);
// false off Linux. One stat, the first time.
bool RunsInFlatpak();

// Agent control is off in Koan's Flatpak for now (#489, PR #514: option A).
// The Flatpak runs in a user namespace of its own, and the kernel won't let
// a process there read a host program's /proc/<pid>/exe (EACCES), so the
// browser can't tell which program connected and can't name it when it
// asks the user. Asking again per `koan` process (option C) is the plan.
// The gateway isn't started there, and Settings shows this text instead of
// the Agent Control pane's rows.
inline constexpr char kAgentControlNotInFlatpak[] =
    "Agent control isn't available in the Flatpak yet. In its sandbox Koan "
    "can't see which program on this computer connects to it, so it couldn't "
    "tell you which program asks. It works in Koan run outside the Flatpak.";

// Why agent control is off on this machine whatever the settings say
// (kAgentControlNotInFlatpak in a Flatpak), or nullptr where it can run.
const char* AgentControlUnavailableReason(bool in_flatpak);
inline const char* AgentControlUnavailableReason() {
  return AgentControlUnavailableReason(RunsInFlatpak());
}

}  // namespace koan::agent

#endif  // KOAN_BROWSER_AGENT_KOAN_AGENT_PLATFORM_H_
