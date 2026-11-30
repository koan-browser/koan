// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_IDS_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_IDS_H_

namespace koan {

// The uBlock Origin Koan builds in (#643, koan_ublock_installer.h). Its ID is
// Koan's own: Chromium derives it from kUBlockOriginPublicKey. The key's
// private half was never kept, so no one can publish anything under this ID.
inline constexpr char kUBlockOriginId[] = "koancjiblbkecmacjenahiifpijdapjl";

// The public key Koan installs it with (the manifest's "key": a
// SubjectPublicKeyInfo, base64).
inline constexpr char kUBlockOriginPublicKey[] =
    "MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAkLaJqi7BbDr/0rq0WUiu"
    "Z67UV7t4kdCLaYloQNAyMF5WFsEIID6DvDhif7W2Uehsc15uMta9P2RWejsa3QzG"
    "kXHSooA6AnV2+491OhhWBcceHVfTTfBOHavv9YNfgcayMqEmejY4q+kltmn51cgP"
    "mAaO9M4rQmsiylD4NCt8K0ogGRf+iSsudG90ozPUy9DVSVdgjMaqWq1HPjBy3SoC"
    "1mibOabOo7cDYVizGrXRXQ+RWo74cJ/Z0ymcF1FI0DwmPjpFHzSo8egllE/AezuN"
    "Plc82kkMwZpwYAD5j2uZZiQ218uZ1wHfxLurm38JTb3GjRaXkuqd3dOm3mEtnja3"
    "RQIDAQAB";

// Other builds of uBlock Origin an import (#645) maps to Koan's, with their
// settings and storage: the Chrome Web Store's (no longer served) and
// Helium's built-in one.
inline constexpr char kUBlockOriginWebStoreId[] =
    "cjpalhdlnbpafiamejdnhcphjbkeiagm";
inline constexpr char kUBlockOriginHeliumId[] =
    "blockjmkbacgjkknlgpkjjiijinjdanf";

}  // namespace koan

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_IDS_H_
