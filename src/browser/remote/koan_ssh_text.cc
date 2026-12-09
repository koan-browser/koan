// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_text.h"

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace koan::remote {

namespace {

bool IsBidiControl(char16_t c) {
  return c == 0x061C || c == 0x200E || c == 0x200F ||
         (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
}

// Characters that draw nothing or break a line where the UI doesn't expect
// one: so two prompts that look the same are the same, and a server's text
// can't fake a line of its own. The format characters (Unicode's Cf) of the
// Basic Multilingual Plane that text from a server has no use for, and the
// line and paragraph separators.
bool IsInvisibleOrSeparator(char16_t c) {
  return c == 0x00AD ||                   // Soft hyphen.
         c == 0x180E ||                   // Mongolian vowel separator.
         (c >= 0x200B && c <= 0x200D) ||  // Zero-width space, (non-)joiner.
         c == 0x2028 || c == 0x2029 ||    // Line and paragraph separators.
         (c >= 0x2060 && c <= 0x2065) ||  // Word joiner, invisible operators.
         (c >= 0x206A && c <= 0x206F) ||  // Deprecated format characters.
         c == 0xFEFF ||                   // Zero-width no-break space.
         (c >= 0xFFF9 && c <= 0xFFFB);    // Interlinear annotations.
}

// The tag characters U+E0000 to U+E007F, as UTF-16: invisible, and able to
// spell hidden text.
constexpr char16_t kTagHighSurrogate = 0xDB40;
bool IsTagLowSurrogate(char16_t c) {
  return c >= 0xDC00 && c <= 0xDC7F;
}

}  // namespace

std::string SanitizeSshText(std::string_view text,
                            size_t max_bytes,
                            bool keep_newlines) {
  const std::string_view cut = base::TruncateUTF8ToByteSize(text, max_bytes);
  // Invalid sequences come out as U+FFFD.
  std::u16string wide;
  base::UTF8ToUTF16(cut.data(), cut.size(), &wide);
  std::u16string clean;
  clean.reserve(wide.size());
  for (size_t i = 0; i < wide.size(); ++i) {
    const char16_t c = wide[i];
    if (c == kTagHighSurrogate && i + 1 < wide.size() &&
        IsTagLowSurrogate(wide[i + 1])) {
      ++i;
      continue;
    }
    if (c == u'\n' && keep_newlines) {
      clean.push_back(c);
    } else if (c == u'\t') {
      clean.push_back(u' ');
    } else if (c < 0x20 || (c >= 0x7F && c < 0xA0) || IsBidiControl(c) ||
               IsInvisibleOrSeparator(c)) {
      continue;
    } else {
      clean.push_back(c);
    }
  }
  return base::UTF16ToUTF8(clean);
}

}  // namespace koan::remote
