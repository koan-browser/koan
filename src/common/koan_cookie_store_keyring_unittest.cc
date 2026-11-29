// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_constants.h"
#include "net/extras/sqlite/cookie_crypto_delegate.h"
#include "net/extras/sqlite/sqlite_persistent_cookie_store.h"
#include "net/log/net_log_with_source.h"
#include "testing/gtest/include/gtest/gtest.h"

// #610: a cancelled keyring prompt must never delete cookies. These run
// upstream's SQLitePersistentCookieStore with Koan's patches
// (patches/net/extras/sqlite/*.patch): a row whose key is only temporarily
// unavailable stays in the database for a later start, a cookie set again
// replaces it, and rows that can never decrypt are still dropped as upstream
// drops them.

namespace koan {
namespace {

using Cookies = std::vector<std::unique_ptr<net::CanonicalCookie>>;

enum class Keyring {
  kUnlocked,
  // The unlock prompt was cancelled: the key is temporarily unavailable.
  kLocked,
  // The key was replaced: "v11" data can never decrypt.
  kKeyLost,
};

constexpr std::string_view kKeyringTag = "v11:";
constexpr std::string_view kFallbackTag = "v10:";

// Stands in for OSCryptAsync's Encryptor on Linux: "v11" data needs the
// keyring's key, "v10" data the fixed fallback key, which is always there.
// New data is "v11" while the keyring answers, else "v10".
class FakeKeyringCrypto : public net::CookieCryptoDelegate {
 public:
  explicit FakeKeyringCrypto(Keyring keyring) : keyring_(keyring) {}

  void Init(base::OnceClosure callback) override { std::move(callback).Run(); }

  bool EncryptString(const std::string& plaintext,
                     std::string* ciphertext) override {
    *ciphertext = base::StrCat(
        {keyring_ == Keyring::kUnlocked ? kKeyringTag : kFallbackTag,
         plaintext});
    return true;
  }

  bool DecryptString(const std::string& ciphertext,
                     std::string* plaintext) override {
    bool unavailable = false;
    return DecryptStringWithKeyStatus(ciphertext, plaintext, &unavailable);
  }

  bool DecryptStringWithKeyStatus(const std::string& ciphertext,
                                  std::string* plaintext,
                                  bool* key_temporarily_unavailable) override {
    *key_temporarily_unavailable = false;
    if (base::StartsWith(ciphertext, kFallbackTag)) {
      *plaintext = ciphertext.substr(kFallbackTag.size());
      return true;
    }
    if (!base::StartsWith(ciphertext, kKeyringTag)) {
      return false;
    }
    if (keyring_ == Keyring::kUnlocked) {
      *plaintext = ciphertext.substr(kKeyringTag.size());
      return true;
    }
    *key_temporarily_unavailable = keyring_ == Keyring::kLocked;
    return false;
  }

 private:
  const Keyring keyring_;
};

class KoanCookieStoreKeyringTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(temp_dir_.CreateUniqueTempDir()); }

  // Starts with the cookie database and `keyring`, as a browser start does,
  // and returns the cookies the store loads.
  Cookies Start(Keyring keyring) {
    store_ = base::MakeRefCounted<net::SQLitePersistentCookieStore>(
        temp_dir_.GetPath().AppendASCII("Cookies"),
        base::SingleThreadTaskRunner::GetCurrentDefault(),
        base::ThreadPool::CreateSequencedTaskRunner({base::MayBlock()}),
        /*restore_old_session_cookies=*/false,
        std::make_unique<FakeKeyringCrypto>(keyring),
        /*enable_exclusive_access=*/false);
    Cookies cookies;
    base::RunLoop run_loop;
    store_->Load(base::BindLambdaForTesting([&](Cookies loaded) {
                   cookies = std::move(loaded);
                   run_loop.Quit();
                 }),
                 net::NetLogWithSource());
    run_loop.Run();
    return cookies;
  }

  // Quits: the store writes what's pending and closes the database.
  void Quit() {
    store_ = nullptr;
    task_environment_.RunUntilIdle();
  }

  void SetCookie(const std::string& name, const std::string& value) {
    const base::Time now = base::Time::Now();
    store_->AddCookie(*net::CanonicalCookie::CreateUnsafeCookieForTesting(
        name, value, "example.com", "/", now, now + base::Days(30),
        /*last_access=*/now, /*last_update=*/now, /*secure=*/false,
        /*httponly=*/false, net::CookieSameSite::NO_RESTRICTION,
        net::COOKIE_PRIORITY_DEFAULT, net::CookieSourceType::kOther));
  }

  static std::string Values(const Cookies& cookies) {
    std::vector<std::string> values;
    for (const auto& cookie : cookies) {
      values.push_back(base::StrCat({cookie->Name(), "=", cookie->Value()}));
    }
    std::sort(values.begin(), values.end());
    return base::JoinString(values, " ");
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir temp_dir_;
  scoped_refptr<net::SQLitePersistentCookieStore> store_;
};

TEST_F(KoanCookieStoreKeyringTest, LockedKeyringKeepsCookiesForTheNextStart) {
  Start(Keyring::kUnlocked);
  SetCookie("sid", "signed-in");
  Quit();

  EXPECT_EQ(Values(Start(Keyring::kLocked)), "");
  Quit();

  EXPECT_EQ(Values(Start(Keyring::kUnlocked)), "sid=signed-in");
  Quit();
}

TEST_F(KoanCookieStoreKeyringTest,
       LockedKeyringStillLoadsTheSitesOtherCookies) {
  Start(Keyring::kUnlocked);
  SetCookie("sid", "signed-in");
  Quit();

  Start(Keyring::kLocked);
  SetCookie("theme", "dark");
  Quit();

  // Upstream drops the site's whole group when one row fails to decrypt.
  EXPECT_EQ(Values(Start(Keyring::kLocked)), "theme=dark");
  Quit();

  EXPECT_EQ(Values(Start(Keyring::kUnlocked)), "sid=signed-in theme=dark");
  Quit();
}

TEST_F(KoanCookieStoreKeyringTest, CookieSetAgainReplacesTheKeptRow) {
  Start(Keyring::kUnlocked);
  SetCookie("sid", "old");
  Quit();

  Start(Keyring::kLocked);
  SetCookie("sid", "new");
  Quit();

  EXPECT_EQ(Values(Start(Keyring::kUnlocked)), "sid=new");
  Quit();
}

TEST_F(KoanCookieStoreKeyringTest, LostKeyStillDropsTheCookies) {
  Start(Keyring::kUnlocked);
  SetCookie("sid", "signed-in");
  Quit();

  EXPECT_EQ(Values(Start(Keyring::kKeyLost)), "");
  Quit();

  EXPECT_EQ(Values(Start(Keyring::kUnlocked)), "");
  Quit();
}

}  // namespace
}  // namespace koan
