// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_text.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace koan::remote {
namespace {

std::string Clean(std::string_view text, bool keep_newlines = true) {
  return SanitizeSshText(text, 1024, keep_newlines);
}

TEST(KoanSshTextTest, KeepsPlainText) {
  EXPECT_EQ(Clean("(me@box) Verification code: "),
            "(me@box) Verification code: ");
  // Letters of any script, and an emoji (a surrogate pair), stay.
  EXPECT_EQ(Clean("\xD0\x9F\xD0\xB0 \xE5\xAF\x86\xE7\xA0\x81 \xF0\x9F\x94\x91"),
            "\xD0\x9F\xD0\xB0 \xE5\xAF\x86\xE7\xA0\x81 \xF0\x9F\x94\x91");
}

TEST(KoanSshTextTest, RemovesControlAndBidiCharacters) {
  EXPECT_EQ(Clean("a\x1b[2Jb\x07\x7F\xC2\x85"
                  "c\xE2\x80\xAE"
                  "d\tz"),
            "a[2Jbcd z");
  EXPECT_EQ(Clean("one\ntwo"), "one\ntwo");
  EXPECT_EQ(Clean("one\ntwo", /*keep_newlines=*/false), "onetwo");
}

TEST(KoanSshTextTest, RemovesInvisibleCharacters) {
  // Zero-width space, non-joiner, joiner, word joiner, byte order mark, soft
  // hyphen.
  EXPECT_EQ(Clean("p\xE2\x80\x8B"
                  "a\xE2\x80\x8C"
                  "s\xE2\x80\x8D"
                  "s\xE2\x81\xA0"
                  "w\xEF\xBB\xBF"
                  "o\xC2\xAD"
                  "rd"),
            "password");
  // Tag characters (U+E0041 "A", U+E007F cancel tag) hide text.
  EXPECT_EQ(Clean("ok\xF3\xA0\x81\x81\xF3\xA0\x81\xBF!"), "ok!");
  // A character just past the tag block stays.
  EXPECT_EQ(Clean("\xF3\xA0\x84\x80"), "\xF3\xA0\x84\x80");
}

TEST(KoanSshTextTest, RemovesLineAndParagraphSeparators) {
  EXPECT_EQ(Clean("line\xE2\x80\xA8"
                  "fake\xE2\x80\xA9"
                  "end"),
            "linefakeend");
}

TEST(KoanSshTextTest, CapsAndRepairsUtf8) {
  EXPECT_EQ(SanitizeSshText(std::string(100, 'x'), 10, true),
            std::string(10, 'x'));
  EXPECT_EQ(Clean("bad\xFF"), "bad\xEF\xBF\xBD");
}

}  // namespace
}  // namespace koan::remote
