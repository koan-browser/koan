#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""A locked keyring never deletes cookies (#610).

Upstream drops a cookie's whole eTLD group from the Cookies database when one
row fails to decrypt, and the Linux keyring provider reports a cancelled
unlock prompt as a permanent failure, so one cancelled prompt signed the user
out of every site for good. Four small patches fix it: the provider reports
its failures as temporary (as SecretPortalKeyProvider does), the network
service's cookie crypto delegate passes the Encryptor's
DecryptFlags::temporarily_unavailable on, and the cookie store keeps such
rows (and lets a cookie set again replace one). This pins what each patch may
change. KoanCookieStoreKeyringTest (koan_unittests) runs the patched store;
scripts/e2e/keyring_cookies.mjs runs it against a locked GNOME Keyring.
"""

import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
PATCHES = ROOT / 'patches'
PROVIDER = 'components/os_crypt/async/browser/freedesktop_secret_key_provider.cc'
DELEGATE = 'net/extras/sqlite/cookie_crypto_delegate.h'
STORE = 'net/extras/sqlite/sqlite_persistent_cookie_store.cc'
NETWORK = 'services/network/network_context.cc'


def changes(upstream):
  lines = (PATCHES / (upstream + '.patch')).read_text().splitlines()
  body = [l for l in lines if not l.startswith(('---', '+++'))]
  removed = [l[1:] for l in body if l.startswith('-')]
  added = [l[1:] for l in body if l.startswith('+')]
  code = [l for l in added if l.strip() and not l.lstrip().startswith('//')]
  return lines, removed, code


class KeyringCookiePatchesTest(unittest.TestCase):

  def test_each_patch_is_for_its_one_file(self):
    for upstream in (PROVIDER, DELEGATE, STORE, NETWORK):
      lines, _, _ = changes(upstream)
      self.assertEqual(lines[0], 'diff --git a/%s b/%s' % (upstream, upstream))
      self.assertEqual(len([l for l in lines if l.startswith('diff --git')]), 1)

  def test_provider_failures_are_temporary(self):
    _, removed, code = changes(PROVIDER)
    self.assertEqual(removed, [
        '           base::unexpected(KeyProvider::KeyError::kPermanentlyUnavailable));'
    ])
    self.assertEqual(code, [
        '           base::unexpected(KeyProvider::KeyError::kTemporarilyUnavailable));'
    ])

  def test_delegate_only_adds_the_default_method(self):
    _, removed, code = changes(DELEGATE)
    self.assertEqual(removed, [])
    self.assertEqual(code, [
        '  virtual bool DecryptStringWithKeyStatus(const std::string& ciphertext,',
        '                                          std::string* plaintext,',
        '                                          bool* key_temporarily_unavailable);',
    ])

  def test_network_service_passes_the_encryptors_flag_on(self):
    _, removed, code = changes(NETWORK)
    self.assertEqual(removed, [])
    text = '\n'.join(code)
    self.assertIn('os_crypt_async::Encryptor::DecryptFlags flags;', text)
    self.assertIn('instance_->DecryptString(ciphertext, plaintext, &flags);', text)
    self.assertIn(
        '*key_temporarily_unavailable = !decrypted && flags.temporarily_unavailable;',
        text)

  def test_store_keeps_rows_whose_key_is_unavailable(self):
    _, removed, code = changes(STORE)
    self.assertEqual(removed, [
        '      bool decrypt_ok = crypto_->DecryptString(encrypted_value, &value);',
        '        ok = false;',
        '      "INSERT INTO cookies (creation_utc, host_key, top_frame_site_key, name, "',
    ])
    text = '\n'.join(code)
    # Only a row that can never decrypt still fails the load (and so drops
    # its eTLD group).
    self.assertIn('        if (!key_temporarily_unavailable) {\n          ok = false;', text)
    self.assertIn('"INSERT OR REPLACE INTO cookies (creation_utc, host_key, "', text)
    # The delegate's default implementation, which says "never temporary".
    self.assertIn('bool CookieCryptoDelegate::DecryptStringWithKeyStatus(', text)
    self.assertIn('  *key_temporarily_unavailable = false;\n'
                  '  return DecryptString(ciphertext, plaintext);', text)

  def test_docs_and_tests_name_it(self):
    rebase = (ROOT / 'docs/REBASE.md').read_text()
    for upstream in (PROVIDER, DELEGATE, STORE, NETWORK):
      self.assertIn('`%s`' % upstream, rebase)
    self.assertIn('Cookies survive a locked keyring (#610)', rebase)
    self.assertIn('If the keyring is locked when Koan starts',
                  (ROOT / 'docs/USAGE.md').read_text())
    for suite in ('keyring_cookies', 'keyring_cookies_clear'):
      self.assertTrue((ROOT / 'scripts/e2e' / (suite + '.mjs')).is_file())
      self.assertIn(suite, rebase)
    self.assertIn('koan_cookie_store_keyring_unittest.cc',
                  (ROOT / 'src/test/BUILD.gn').read_text())


if __name__ == '__main__':
  unittest.main()
