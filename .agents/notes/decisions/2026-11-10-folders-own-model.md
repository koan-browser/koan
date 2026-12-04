# Folders are Koan's own model, drawn by upstream's tab strip

> Date: 2026-11-10 · Status: accepted · Decided by: agent (reviewed)

A folder is a Koan object per window (name, collapsed, parent folder, Space, tab handles). Its tabs stay ordinary tabs of the Space, pinned to it as in Zen, so folders sit in the pinned section. One hook in the Space group's vertical layout draws a folder row before each folder's tabs, indents tabs 14 px per level and hides a collapsed folder's tabs after upstream's layout animation. Drag, close, hover cards and tab context menus stay upstream's; drags are resolved when they end. Folders persist through Koan's session data with no session patch of their own: the tree in the window's data and a folder token in each tab's data, so membership follows the tab, not its index. Without a session restore, a profile pref brings back the folders of the window the user was in.

Why: Zen's folders are nested Firefox tab groups, but Chromium's tab groups can't nest or be pinned, and Koan's Spaces already are tab groups.

Consequence / code: `src/browser/ui/views/koan_folder_controller.cc`, `src/browser/koan_folder_tree.cc`, `src/browser/ui/views/koan_session_data.h`, `patches/chrome/browser/ui/views/tabs/common/tab_group_view_vertical_layout.cc.patch`. Related: https://github.com/koan-browser/koan/issues/42, https://github.com/koan-browser/koan/pull/60, [folders](../features/folders.md), [pinned-essentials](../features/pinned-essentials.md).
