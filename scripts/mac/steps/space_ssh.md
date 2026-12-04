# Steps: a Space over SSH (#445, #470)

For the hands-on tester on the Mac, against a real host on the LAN where the tester's own key already works
(the user's Linux box; called `<box>` here). The design note is `.agents/notes/upstream/remote-spaces.md`. The Linux
test of the PR ran the same checks against a throwaway sshd; these steps are the Mac's: Apple's `/usr/bin/ssh`,
sleep, Wi-Fi and the Local Network prompt.

## Before

- On `<box>`, run a page only it serves: `python3 -m http.server --bind 127.0.0.1 3000` in a folder with an
  `index.html` that says "served by the box". On the Mac, run `python3 -m http.server --bind 127.0.0.1 3000` in a
  folder whose `index.html` says "served by the Mac".
- To see the host-key prompt, remove `<box>` from the Mac's known hosts first: `ssh-keygen -R <box>` (and its IP address, if you connect by name and it was saved by
  address too). `ssh-keygen -R` keeps a copy of the old file next to it (`known_hosts.old`); put it back at the
  end if you prefer.
- Note the box's key fingerprint on the box: `ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub`.
- Quit any `ssh -D` you started for #445's manual setup, and start Koan without `--koan-container-proxy`.

## Steps

1. **Set the host from the UI.** Create a Space "Box" with a new profile "Box" (Create Space form, Profile row, or
   the Space menu's Set Profile > New Profile…). Right-click the Space's header > **Connect over SSH…**, type
   `<box>` (a `Host` from `~/.ssh/config` works), Save. Expected: a dot appears at the end of the header. Settings >
   Tab Management > Profiles shows "SSH <box> · …" on the Box profile.
2. **No profile, no tunnel.** In a Space with the Default profile, Connect over SSH… asks for a profile first and
   saves nothing.
3. **First connection and host key.** In the Box Space, open a tab to `http://localhost:3000`. Expected: the page
   fails at first (the tunnel is connecting; never the Mac's page), a **Trust <box>?** dialog shows the fingerprint,
   with **Don’t Connect** focused. macOS may ask "Koan would like to find devices on your local network": Allow.
   Compare the fingerprint with the box's; click **Trust and Connect**. Expected: the dot turns green, the tab
   reloads by itself and shows "served by the box". `ps -axo pid,pgid,command | grep 'ssh -N'` shows one ssh.
4. **Refusing a key.** Remove the key again (`ssh-keygen -R <box>`), click the dot > **Reconnect**, then **Don’t
   Connect**. Expected: the dot turns red, its tooltip says the host's key wasn't trusted, and no page loads in the
   Space. Reconnect and trust it again to go on.
5. **Other Spaces are direct.** In another Space, `http://localhost:3000` shows "served by the Mac".
6. **Hot reload / WebSocket.** If the box runs a dev server with hot reload, edit a file there: the page in the Box
   Space updates.
7. **Fail closed.** On the box, `sudo systemctl stop sshd` is not enough (the open connection stays); instead,
   disconnect it: on the box `sudo ss -K dport = :22` or reboot it, or pull its network cable. Expected within
   ~30 s: the dot turns yellow (reconnecting) or red, and reloading the tab gives an error page, never the Mac's
   page. Bring the box back: the dot turns green again by itself (backoff up to 60 s) or at once with
   **Reconnect**.
8. **Wi-Fi off and on.** Turn Wi-Fi off for 20 s. Expected: the dot leaves green, pages in the Box Space fail (not
   the Mac's page). Turn Wi-Fi on: it reconnects without asking anything (your key is in the agent) and
   `localhost:3000` works again. One ssh in `ps` afterwards.
9. **Sleep and wake.** Close the lid (or Apple menu > Sleep) for a minute, wake. Expected: the tunnel restarts
   (dot yellow, then green) and the page reloads fine. One ssh in `ps`.
10. **Password or 2FA (if you can).** If the box allows passwords for a test user, Connect over SSH… with
    `testuser@<box>`: a **Sign in to …** dialog asks for the password, the field is masked, Cancel stops the attempt
    (dot red, "Sign-in cancelled") and the box's `journalctl -u sshd` shows no failed password for it. Sign In
    connects. Koan keeps nothing: the next connection asks again.
11. **Last tab closed.** Close every tab of the Box profile (Essentials and pinned too). Expected: about 30 s later
    the ssh is gone from `ps`; the dot is grey ("Not connected"). Open a tab in the Space: it connects again.
12. **Quit.** With the tunnel connected, quit Koan (Cmd+Q). Expected: no `ssh -N` left in `ps` a few seconds later.
    Also force-quit Koan (Activity Monitor) with the tunnel up: the ssh is gone within ~3 s.
13. **Back to direct.** Connect over SSH…, empty the field, Save. Expected: the dot goes, `localhost:3000` in the
    Box Space shows the Mac's page, no ssh in `ps`.

Report each step with what was seen, and any ssh line from the dot's menu when something failed. If the dot turns
red with "Koan couldn't confirm the tunnel", or keeps reconnecting with "didn't answer within 30 seconds", while a
terminal's ssh to the same host works (step 3), Apple's ssh
prints different lines from OpenSSH's: say so, with the output of
`ssh -v -N -D 1080 -o PermitLocalCommand=yes -o "LocalCommand=/bin/sh -c 'echo koan-ssh-ready 0123456789abcdef >&2'" <box>`
(the "Authenticated to", "Local forwarding listening" and "koan-ssh-ready" lines, in that order).

Review-3 additions:
- With `StrictHostKeyChecking accept-new` under `Host *` in `~/.ssh/config` and nitro removed from `known_hosts`,
  the Trust dialog still appears, and `known_hosts` has no nitro entry until Trust and Connect.
- A host that sends an SSH version line and then nothing (on nitro: `(printf 'SSH-2.0-tarpit\r\n'; sleep 600) | nc -l 2222`, host `nitro:2222`): about 30 s after
  the tab opens the dot says "Reconnecting: The host or the network didn't answer within 30 seconds", then turns
  yellow again for the next attempt (review 4: a stall before sign-in is retried, with a growing wait).
