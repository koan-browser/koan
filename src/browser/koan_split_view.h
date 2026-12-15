// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SPLIT_VIEW_H_
#define KOAN_BROWSER_KOAN_SPLIT_VIEW_H_

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace koan {

// Split view is Chromium's split tabs (TabStripModel's split API, a
// SplitTabCollection in the tab tree), so session restore, extensions
// (splitViewId) and the tab strip API see the same split; the shell draws
// it (shell/src/content_region.ts). These are the commands Chromium has no
// command id for; their keys are in koan_accelerators.cc. Chromium's own
// "new split with a tab picker" (IDC_NEW_SPLIT_TAB) keeps its key.
// Note: .agents/notes/features/split-view.md
inline constexpr int kSplitSideBySideCommand = 61100;
inline constexpr int kSplitStackedCommand = 61101;
inline constexpr int kUnsplitCommand = 61102;

// The active tab and a partner into a split, side by side or stacked; an
// active tab already split changes layout instead. The partner is the other
// selected tab when exactly two are selected, else the next unsplit tab after
// the active one (wrapping) that is pinned as it is. False when there is no
// partner: the caller then opens Chromium's new split with its tab picker.
bool SplitActiveTab(BrowserWindowInterface* browser, bool stacked);

// The active tab's split back to two tabs. False when it isn't split.
bool UnsplitActiveTab(BrowserWindowInterface* browser);

// The divider let go: the share of the split's first pane (0.1 to 0.9).
void SetSplitRatio(BrowserWindowInterface* browser,
                   tabs::TabInterface* tab,
                   double ratio);

// True when both pages belong to the same split, so switching focus between
// them keeps the outgoing pane visible.
bool AreInSameSplit(content::WebContents* a, content::WebContents* b);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SPLIT_VIEW_H_
