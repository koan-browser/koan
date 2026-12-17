// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Model and builder for Koan's sidebar right-click context menu. Kept pure so
// the item list, platform shortcuts and enabled/visible states are tested
// directly without a browser (shell/tools/test_sidebar_menu.mjs).

export type SidebarMenuActionId =
    'new-tab'|'reopen-closed-tab'|'new-window'|'new-incognito-window'|
    'toggle-sidebar'|'toggle-sidebar-position'|'reset-sidebar-width'|
    'bookmarks-panel'|'history'|'downloads'|'settings';

export interface SidebarMenuContext {
  compact: boolean;
  sidebarRight: boolean;
  sidebarLayoutCore: boolean;
  hasCustomWidth: boolean;
  bookmarksShown: boolean;
  isMac: boolean;
  commandStates: Record<string, boolean>;
}

export type SidebarMenuEntry =
    {type: 'separator', id: string}|
    {
      type: 'action',
      id: SidebarMenuActionId,
      label: string,
      shortcut: string,
      disabled: boolean,
    };

type MenuSpec =
    {type: 'separator', id: string}|
    {
      type: 'action',
      id: SidebarMenuActionId,
      label: string|((ctx: SidebarMenuContext) => string),
      shortcut: [string, string],
      visible?: (ctx: SidebarMenuContext) => boolean,
      usesCommandState?: boolean,
    };

const SIDEBAR_MENU_SPEC: readonly MenuSpec[] = [
  {
    type: 'action',
    id: 'new-tab',
    label: 'New tab',
    shortcut: ['⌘T', 'Ctrl+T'],
  },
  {
    type: 'action',
    id: 'reopen-closed-tab',
    label: 'Reopen closed tab',
    shortcut: ['⇧⌘T', 'Ctrl+Shift+T'],
    usesCommandState: true,
  },
  {
    type: 'action',
    id: 'new-window',
    label: 'New window',
    shortcut: ['⌘N', 'Ctrl+N'],
    usesCommandState: true,
  },
  {
    type: 'action',
    id: 'new-incognito-window',
    label: 'New incognito window',
    shortcut: ['⇧⌘N', 'Ctrl+Shift+N'],
    usesCommandState: true,
  },
  {type: 'separator', id: 'sep-layout'},
  {
    type: 'action',
    id: 'toggle-sidebar',
    label: ctx => ctx.compact ? 'Show sidebar' : 'Hide sidebar',
    shortcut: ['⌘S', 'Ctrl+S'],
  },
  {
    type: 'action',
    id: 'toggle-sidebar-position',
    label: ctx => ctx.sidebarRight ? 'Move sidebar to left' :
                                     'Move sidebar to right',
    shortcut: ['', ''],
    visible: ctx => ctx.sidebarLayoutCore,
    usesCommandState: true,
  },
  {
    type: 'action',
    id: 'reset-sidebar-width',
    label: 'Reset sidebar width',
    shortcut: ['', ''],
    visible: ctx => ctx.hasCustomWidth,
  },
  {type: 'separator', id: 'sep-nav'},
  {
    type: 'action',
    id: 'bookmarks-panel',
    label: ctx => ctx.bookmarksShown ? 'Back to tabs' : 'Bookmarks',
    shortcut: ['⇧⌘B', 'Ctrl+Shift+B'],
  },
  {
    type: 'action',
    id: 'history',
    label: 'History',
    shortcut: ['⌘Y', 'Ctrl+H'],
    usesCommandState: true,
  },
  {
    type: 'action',
    id: 'downloads',
    label: 'Downloads',
    shortcut: ['⇧⌘J', 'Ctrl+J'],
    usesCommandState: true,
  },
  {
    type: 'action',
    id: 'settings',
    label: 'Settings',
    shortcut: ['⌘,', ''],
    usesCommandState: true,
  },
];

export function buildSidebarMenuItems(
    ctx: SidebarMenuContext): SidebarMenuEntry[] {
  const entries: SidebarMenuEntry[] = [];
  for (const spec of SIDEBAR_MENU_SPEC) {
    if (spec.type === 'separator') {
      entries.push({type: 'separator', id: spec.id});
      continue;
    }
    if (spec.visible && !spec.visible(ctx)) {
      continue;
    }
    entries.push({
      type: 'action',
      id: spec.id,
      label: typeof spec.label === 'function' ? spec.label(ctx) : spec.label,
      shortcut: ctx.isMac ? spec.shortcut[0] : spec.shortcut[1],
      disabled: !!spec.usesCommandState && ctx.commandStates[spec.id] === false,
    });
  }
  return entries;
}
