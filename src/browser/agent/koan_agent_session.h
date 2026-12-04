// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_AGENT_KOAN_AGENT_SESSION_H_
#define KOAN_BROWSER_AGENT_KOAN_AGENT_SESSION_H_

#include <stdint.h>

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/clock.h"
#include "base/time/tick_clock.h"
#include "base/time/time.h"
#include "base/values.h"
#include "koan/browser/agent/koan_agent_auth.h"
#include "koan/browser/agent/koan_agent_frame.h"

// One connection's authentication, as a state machine over frames
// (.agents/notes/design/agent-control.md sections 4.1 and 5): pairing a new
// client, proving a paired one, and nothing else. It reads and writes frames
// and asks the delegate for a decision from the user; it has no socket, no
// keychain and no UI, so all of it is testable.
//
// An authenticated session answers Koan.status itself and hands every other
// message to SessionDelegate::Forward() (the gateway passes it to the CDP
// facade, koan_agent_facade.h, which applies the method policy and the
// filters). A delegate that does not forward has it refused with
// Koan.unavailable.
//
// Messages are JSON in CDP's shape, {"id": N, "method": "Koan.x", "params":
// {}}, answered by {"id": N, "result": {}} or
// {"id": N, "error": {"code": -32000, "message": "...", "data": "Koan.code"}}.
//
//   Koan.pair {publicKey (base64, 32 bytes), label, capabilities: [names],
//              proof (base64, 64 bytes)}
//     asks the user to approve a new client; answers {clientId, capabilities}.
//     proof is the key's signature of PairingMessage(publicKey, label), so only
//     a holder of the private key can offer it. The client then authenticates;
//     pairing does not.
//   Koan.authenticate {clientId}              -> {nonce (base64, 32 bytes)}
//   Koan.authenticate {clientId, signature}   -> {authenticated: true, ...}
//     signature is the Ed25519 signature of ProofMessage(clientId, nonce). A
//     nonce is given for any well-formed id and the one answer to a failed
//     proof is Koan.authFailed, so nothing tells an unknown id, an expired
//     pairing and a wrong signature apart.
//   Koan.authenticate {clientId, signature, probe: true}
//     -> {paired: true, approvalNeeded, reason?}
//     the same proof, for `koan status`: says whether the pairing is good
//     and whether a connection from this peer would be asked about, without
//     asking, pinning or authenticating. A failed probe fails as above.
//   Koan.status (after authentication)        -> {clientId, capabilities}
//
// The order is: verify the proof, then ask the user, then pin. A prompt about a
// changed program or chain is only ever shown to a peer that has proved it
// holds the key, and nothing is written to the pin before the user has said
// yes.
//
// An unverified peer (PeerIdentity::unverified(): a program on the host,
// connecting to Koan in its Linux Flatpak) has no program to pin. Its pairing
// stores the key and no pin, and every connection that proves a key is asked
// about once per process (ApprovalKind::kNewProcess): the user's yes is kept
// in ProcessApprovals for that client and that process, for as long as the
// process runs (its pidfd), so the same process reconnecting is not asked
// again, and another process, even a copy of the same program, is. The
// process that paired is approved by the pairing itself.
namespace koan::agent {

enum class CloseReason {
  kProtocolViolation,
  kTooManyFailures,
  kBlocked,
  kPairingDenied,
  kTimeout,
  // The OS did not say who the peer is, or it is another user.
  kUnknownPeer,
  // The client was revoked or its pairing expired while connected.
  kRevoked,
  kExpired,
};

enum class ApprovalKind {
  // A client that has not paired.
  kNewClient,
  // A paired client connecting from another executable, or with another
  // signature, than the one that paired.
  kPeerChanged,
  // The paired program is the same but the agent that started it is not among
  // its ancestors any more. Asked once per client and chain while Koan runs.
  kChainChanged,
  // A paired client from an unverified peer (Koan's Flatpak, a program on the
  // host) whose process the user has not allowed yet. Asked once per process,
  // for as long as it runs.
  kNewProcess,
};

struct ApprovalRequest {
  // Unique in the process, not in the session: a dialog manager that routes the
  // answer by id alone cannot mix up two sessions.
  uint64_t id = 0;
  ApprovalKind kind = ApprovalKind::kNewClient;
  // As the OS reports it: what the dialog's headline shows.
  PeerIdentity peer;
  // What the client calls itself ("calls itself ..."): the label it asks to
  // pair with, or, for kNewProcess, the one it paired with.
  std::string claimed_label;
  ClientCapabilities requested;
  // For a change: the client and what it was paired as. An empty
  // previous.agent.path means the chain was unknown when it paired.
  std::string client_id;
  PinnedIdentity previous;
};

// Why a paired client is asked about again (kPeerChanged, kChainChanged or
// kNewProcess), as the client is told while the dialog is open and when it is
// refused or times out (Koan.approvalPending, Koan.pairingTimeout): which
// program, by its file name, is not the one that paired, or that Koan can't
// check which program a process runs. Empty for a new client.
std::string ReapprovalReason(ApprovalKind kind,
                             const PinnedIdentity& previous,
                             const PeerIdentity& peer);

// A message from an authenticated client that is not the session's own: the
// parsed JSON, which the facade judges and re-serialises (never the bytes the
// client sent).
struct AgentMessage {
  AgentMessage();
  AgentMessage(AgentMessage&&);
  AgentMessage& operator=(AgentMessage&&);
  ~AgentMessage();

  int id = 0;
  std::string method;
  base::DictValue params;
  // CDP's flat-mode session, if the client named one.
  std::optional<std::string> session_id;
  // Who sent it, and what the user allows that client now.
  std::string client_id;
  ClientCapabilities capabilities;
};

// The processes of unverified peers (PeerIdentity::unverified_process) the
// user has allowed, each as one client, for as long as the process runs. The
// gateway keeps one, on its sequence; it goes with the gateway (when Agent
// ready goes off, or every pairing is forgotten).
//
// An entry holds the process's liveness check (the gateway's: the resolver's
// Unchanged() on the pidfd it keeps open), and is forgotten as soon as that
// says the process has exited. While it lives its pid can't be given to
// another process, so the key (procfs device, pid, start) names it alone.
class ProcessApprovals {
 public:
  // More processes than this, and the oldest approval goes: each one took a
  // yes from the user, and they are limited to a few a minute.
  static constexpr size_t kMaxProcesses = 64;

  // Whether the approved process still runs. Never null in an entry.
  using Liveness = base::RepeatingCallback<bool()>;

  ProcessApprovals();
  ProcessApprovals(const ProcessApprovals&) = delete;
  ProcessApprovals& operator=(const ProcessApprovals&) = delete;
  ~ProcessApprovals();

  // The user allowed `process` as `client_id`. Ignored for an empty process
  // or a null `alive`.
  void Add(std::string_view client_id,
           std::string_view process,
           Liveness alive);
  // Whether `process` was allowed as `client_id` and still runs.
  bool Has(std::string_view client_id, std::string_view process);
  // Drops the approvals of processes that have exited.
  void ForgetExited();
  // Drops every approval of a client (revoked).
  void ForgetClient(std::string_view client_id);

  size_t size() const { return entries_.size(); }

 private:
  struct Entry {
    Entry();
    Entry(Entry&&);
    Entry& operator=(Entry&&);
    ~Entry();

    std::string client_id;
    std::string process;
    Liveness alive;
  };

  std::vector<Entry> entries_;
};

struct ApprovalDecision {
  bool approved = false;
  // What the user allows; never more than was requested.
  ClientCapabilities granted;
};

class SessionDelegate {
 public:
  virtual ~SessionDelegate();

  virtual void Send(std::vector<uint8_t> frame) = 0;
  // The session is over; the connection must be closed.
  virtual void Close(CloseReason reason) = 0;
  // Show the user the request. The answer comes back through
  // Session::OnApprovalDecision() with the same id, or never (the session times
  // the request out).
  virtual void RequestApproval(const ApprovalRequest& request) = 0;
  // Whether the process on the other end is still the one the session was made
  // for. The session asks before it verifies a proof and before it applies the
  // user's approval; a socket survives an exec (and a fork) of its peer, so the
  // identity taken at accept is not good for ever. False, or a lookup that
  // failed, ends the session (kUnknownPeer): this must fail closed. It is also
  // asked before a dialog is built, so that the user is not shown a program the
  // peer no longer is. After authentication it is not asked again: the client
  // holds a key, and a client that exec'd another program still holds it.
  virtual bool PeerUnchanged() = 0;
  // An authenticated client's message for the tabs. Returns false if nothing
  // takes it (the session then answers Koan.unavailable).
  virtual bool Forward(AgentMessage message);
  // Whether the peer's process still runs, asked later and from outside the
  // session (ProcessApprovals): it must not depend on the connection, which
  // ends long before the process may. The default says no, so an approval
  // given through a delegate without one is never found again.
  virtual ProcessApprovals::Liveness PeerLiveness();
};

struct SessionEnvironment {
  SessionEnvironment();
  SessionEnvironment(const SessionEnvironment&);
  SessionEnvironment& operator=(const SessionEnvironment&);
  ~SessionEnvironment();

  raw_ptr<ClientStore> store;
  // Must outlive every session: a session gives back its open prompt when it
  // is destroyed.
  raw_ptr<RateLimiter> limiter;
  // The user the browser runs as. A peer of another uid is refused, and so is
  // every peer while this is unset.
  std::optional<uint32_t> browser_uid;
  // "clientId|chain digest" of chains the user accepted since Koan started.
  raw_ptr<std::set<std::string>> accepted_chains;
  // The processes of unverified peers the user allowed. May be null: every
  // connection of an unverified peer is then asked about.
  raw_ptr<ProcessApprovals> process_approvals;
  raw_ptr<const base::TickClock> tick_clock;
  raw_ptr<const base::Clock> clock;
  // Fills the span with random bytes: nonces and client ids. base::RandBytes in
  // production; tests pass a fixed sequence.
  base::RepeatingCallback<void(base::span<uint8_t>)> random_bytes;
};

class Session {
 public:
  enum class State {
    kUnauthenticated,
    kAwaitingApproval,
    kAwaitingProof,
    kAuthenticated,
    kClosed,
  };

  // How long a nonce is valid, a prompt may stay open, and a frame may stay
  // unfinished.
  static constexpr base::TimeDelta kNonceLifetime = base::Seconds(10);
  static constexpr base::TimeDelta kApprovalTimeout = base::Seconds(60);
  static constexpr base::TimeDelta kFrameTimeout = base::Seconds(10);
  // How long a connection may take to authenticate, from when it was made, not
  // counting the time a prompt to the user was open. Whatever it does in the
  // meantime: a peer that keeps a connection busy without finishing is closed
  // like one that is idle.
  static constexpr base::TimeDelta kPreAuthDeadline = base::Seconds(30);

  Session(PeerIdentity peer,
          SessionEnvironment environment,
          SessionDelegate* delegate);
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;
  ~Session();

  // Bytes from the socket.
  void OnBytesReceived(base::span<const uint8_t> bytes);

  // The user's answer to an ApprovalRequest. Ignored if `request_id` is not the
  // pending one. The peer's identity is fixed when the session is made; the
  // gateway must take it again when the user answers (the dialog can stay open
  // for a minute and the peer can exec another program meanwhile) and pass a
  // denial instead of the approval if it is not the one the dialog described.
  void OnApprovalDecision(uint64_t request_id, ApprovalDecision decision);

  // Called by the gateway about once a second: expires a nonce, a prompt and an
  // unfinished frame, and drops an authenticated session whose client was
  // revoked or whose pairing expired.
  void CheckTimeouts();

  // The store removed this client: close at once if this session is it. (Every
  // request and CheckTimeouts() also look the client up, so a session is gone
  // within a request or a second even if nobody calls this.)
  void OnClientRevoked(std::string_view client_id);

  State state() const { return state_; }
  // Set once authenticated.
  const std::string& client_id() const { return client_id_; }
  const ClientCapabilities& capabilities() const { return capabilities_; }

 private:
  struct Pending;

  void Drain();
  void HandleFrame(base::span<const uint8_t> payload);
  void HandleUnauthenticated(int id,
                             const std::string& method,
                             const base::DictValue& params);
  void HandleAuthenticated(int id,
                           const std::string& method,
                           const base::DictValue* params,
                           const std::string* session_id);
  void HandlePair(int id, const base::DictValue& params);
  void HandleAuthenticate(int id, const base::DictValue& params);
  void BeginProof(int id, const std::string& client_id);
  void FinishProof(int id, const base::DictValue& params);
  void CompleteAuthentication(int id, const ClientRecord& record);
  // FinishProof() for an unverified peer, once the key has verified.
  void FinishUnverifiedProof(int id, bool probe, const ClientRecord& record);
  // The user allowed this peer's process as `client_id` (unverified peers).
  void RememberProcess(const std::string& client_id);
  // Whether the peer is a known process of the browser's own user; closes if
  // not.
  bool CheckPeer();
  // Whether the authenticated client is still paired and unexpired; closes if
  // not. Refreshes the capabilities from the store.
  bool StillPaired();

  // Opens a prompt if the limits allow; false (after answering) if not.
  bool Ask(int id, ApprovalRequest request, Pending pending);
  void ReleasePrompt();
  void Fail(int id, const std::string& code, const std::string& message);
  void CountFailure();
  void Reply(int id, base::DictValue result);
  void ReplyError(int id, const std::string& code, const std::string& message);
  void Send(const base::DictValue& message);
  void Close(CloseReason reason);
  void CountDenial();
  base::TimeTicks Now() const;
  std::string NewClientId();

  const PeerIdentity peer_;
  const std::string peer_key_;
  SessionEnvironment env_;
  raw_ptr<SessionDelegate> delegate_;
  FrameDecoder decoder_;
  State state_ = State::kUnauthenticated;
  // Whether this session holds the limiter's open prompt.
  bool holds_prompt_ = false;

  std::unique_ptr<Pending> pending_;
  // The nonce handed out, and for whom, until it is answered or expires.
  std::vector<uint8_t> nonce_;
  std::string nonce_client_id_;
  base::TimeTicks nonce_deadline_;

  base::TimeTicks partial_since_;
  // For the pre-authentication deadline.
  base::TimeTicks created_;
  base::TimeTicks prompt_open_since_;
  base::TimeDelta prompt_total_;

  // Everything runs on the sequence that made the session. A user's answer from
  // another thread is the owner's to post (the gateway does).
  SEQUENCE_CHECKER(sequence_checker_);

  std::string client_id_;
  ClientCapabilities capabilities_;
};

}  // namespace koan::agent

#endif  // KOAN_BROWSER_AGENT_KOAN_AGENT_SESSION_H_
