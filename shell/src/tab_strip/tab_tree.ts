// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// A mirror of the browser's tab tree (window > pinned / unpinned > groups,
// splits > tabs), kept up to date from the tab strip API's events, and turned
// into the rows the sidebar draws. The core owns the truth; this only follows
// it (shell/AGENTS.md, "The shell is a view").

import type {Container, SplitTabVisualData, Tab, TabGroupVisualData} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';
import {SplitTabVisualData_Layout} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';
import type {Position} from '/tab_strip_api/tab_strip_api_types.mojom-webui.js';

type Kind = 'tab'|'group'|'pinned'|'unpinned'|'split'|'collection';

interface Node {
  id: string;
  kind: Kind;
  tab?: Tab;
  group?: TabGroupVisualData;
  split?: SplitTabVisualData;
  children: Node[];
}

// Two tabs shown together (Chromium's split tabs): the first fills the start
// (or top) `ratio` of the page card. Note: .agents/notes/features/split-view.md
export interface Split {
  id: string;
  tabIds: string[];
  stacked: boolean;
  ratio: number;
}

export interface TabRow {
  type: 'tab';
  id: string;
  tabData: Tab;
  pinned: boolean;
  // A pinned tab shown as a tile above the pinned rows (Essentials). The
  // core says which (koan-pinned-tabs); the tree doesn't know.
  tile: boolean;
  // Set when the tab is in a tab group.
  groupId?: string;
  groupColor?: number;
  // Position within the visible rows of its group, for the continuous rail.
  groupPos?: 'first'|'middle'|'last'|'only';
  // Set when the tab is in a split: its first or second tab, drawn as one
  // unit.
  split?: 'start'|'end';
}

export interface GroupRow {
  type: 'group';
  id: string;
  groupData: TabGroupVisualData;
  tabCount: number;
}

// The line between pinned tabs and the rest. A tab dragged across it is
// pinned or unpinned; with no pinned tabs it shows only during a drag, as the
// place to drop a tab to pin it. The same between the tiles and the pinned
// rows: a tab dragged across it becomes a tile or stops being one.
export interface DividerRow {
  type: 'divider';
  id: string;
}

export const DIVIDER_ID = 'pinned-divider';
export const TILE_DIVIDER_ID = 'tile-divider';

export type Row = TabRow|GroupRow|DividerRow;

function nodeFromContainer(container: Container): Node {
  const data = container.data;
  let node: Node;
  if (data.tab) {
    node = {id: data.tab.id, kind: 'tab', tab: data.tab, children: []};
  } else if (data.tabGroup) {
    node = {
      id: data.tabGroup.id,
      kind: 'group',
      group: data.tabGroup.data,
      children: [],
    };
  } else if (data.pinnedTabs) {
    node = {id: data.pinnedTabs.id, kind: 'pinned', children: []};
  } else if (data.unpinnedTabs) {
    node = {id: data.unpinnedTabs.id, kind: 'unpinned', children: []};
  } else if (data.splitTab) {
    node = {
      id: data.splitTab.id,
      kind: 'split',
      split: data.splitTab.data,
      children: [],
    };
  } else {
    const id = data.tabStrip?.id ?? data.window?.id ?? '';
    node = {id, kind: 'collection', children: []};
  }
  node.children = (container.children || []).map(nodeFromContainer);
  return node;
}

export class TabTree {
  private root_: Node;
  private nodes_ = new Map<string, Node>();
  private parents_ = new Map<string, Node>();
  // Split nodes tracked incrementally so fireSplits_() stays O(splits) on
  // every structural event, even with thousands of tabs (#835).
  private splitNodes_ = new Set<Node>();

  constructor(snapshot: Container) {
    this.root_ = nodeFromContainer(snapshot);
    this.index_(this.root_);
  }

  // Events --------------------------------------------------------------------

  insertTab(tab: Tab, position: Position) {
    this.insert_({id: tab.id, kind: 'tab', tab, children: []}, position);
  }

  // Returns the collection's id.
  insertCollection(container: Container, position: Position): string {
    const node = nodeFromContainer(container);
    this.insert_(node, position);
    return node.id;
  }

  remove(id: string) {
    const node = this.nodes_.get(id);
    const parent = this.parents_.get(id);
    if (!node || !parent) {
      return;
    }
    detach(parent, node);
    this.unindex_(node);
  }

  move(id: string, to: Position) {
    const node = this.nodes_.get(id);
    const parent = this.parents_.get(id);
    if (!node || !parent) {
      return;
    }
    detach(parent, node);
    this.parents_.delete(id);
    this.place_(node, to);
  }

  updateTab(tab: Tab) {
    const node = this.nodes_.get(tab.id);
    if (node) {
      node.tab = tab;
    }
  }

  updateGroup(id: string, data: TabGroupVisualData) {
    const node = this.nodes_.get(id);
    if (node) {
      node.group = data;
    }
  }

  updateSplit(id: string, data: SplitTabVisualData) {
    const node = this.nodes_.get(id);
    if (node) {
      node.split = data;
    }
  }

  // Queries -------------------------------------------------------------------

  hasSplits(): boolean {
    return this.splitNodes_.size > 0;
  }

  // Every split of the window, in tab order.
  splits(): Split[] {
    const splits: Split[] = [];
    for (const node of this.splitNodes_) {
      if (!node.split) {
        continue;
      }
      splits.push({
        id: node.id,
        tabIds: node.children.filter(c => c.kind === 'tab').map(c => c.id),
        stacked: node.split.layout === SplitTabVisualData_Layout.kStacked,
        ratio: node.split.splitRatio,
      });
    }
    return splits;
  }

  tab(id: string): Tab|undefined {
    return this.nodes_.get(id)?.tab;
  }

  group(id: string): TabGroupVisualData|undefined {
    return this.nodes_.get(id)?.group;
  }

  // The ids of the tabs under `id` (a group's, even while it is collapsed).
  tabIdsIn(id: string): string[] {
    const ids: string[] = [];
    const walk = (node: Node) => {
      if (node.tab) {
        ids.push(node.id);
      }
      node.children.forEach(walk);
    };
    const node = this.nodes_.get(id);
    if (node) {
      walk(node);
    }
    return ids;
  }

  // Every unpinned tab's id in tree order, including tabs inside collapsed
  // groups.
  unpinnedTabIds(): string[] {
    const unpinned = [...this.nodes_.values()].find(n => n.kind === 'unpinned');
    return unpinned ? this.tabIdsIn(unpinned.id) : [];
  }

  // The path (window, tab strip, collection) to the pinned tabs' collection,
  // as the tab strip API's positions take it; null before the snapshot has
  // one.
  pinnedPath(): string[]|null {
    const pinned = [...this.nodes_.values()].find(n => n.kind === 'pinned');
    return pinned ? this.pathTo(pinned.id) : null;
  }

  // The same path to the collection `id` (a tab group's); null when the
  // tree has no such node.
  pathTo(id: string): string[]|null {
    if (!this.nodes_.has(id)) {
      return null;
    }
    const path = [id];
    for (let parent = this.parents_.get(id); parent;
         parent = this.parents_.get(parent.id)) {
      path.unshift(parent.id);
    }
    if (path[0] !== this.root_.id) {
      path.unshift(this.root_.id);
    }
    return path;
  }

  tabs(): Tab[] {
    const tabs: Tab[] = [];
    const walk = (node: Node) => {
      if (node.tab) {
        tabs.push(node.tab);
      }
      node.children.forEach(walk);
    };
    walk(this.root_);
    return tabs;
  }

  // What the sidebar draws, top to bottom. A collapsed group keeps its header
  // and hides its tabs, except the active one (as Chrome does).
  rows(): Row[] {
    const rows: Row[] = [];
    const walk = (node: Node, pinned: boolean, group?: Node, split?: Node) => {
      switch (node.kind) {
        case 'tab':
          if (group?.group?.isCollapsed && !node.tab!.isActive) {
            return;
          }
          rows.push({
            type: 'tab',
            id: node.id,
            tabData: node.tab!,
            pinned,
            tile: false,
            groupId: group?.id,
            groupColor: group?.group?.color,
            split: split ? (split.children[0] === node ? 'start' : 'end') :
                           undefined,
          });
          return;
        case 'group':
          rows.push({
            type: 'group',
            id: node.id,
            groupData: node.group!,
            tabCount: countTabs(node),
          });
          node.children.forEach(child => walk(child, pinned, node));
          return;
        case 'split':
          node.children.forEach(child => walk(child, pinned, group, node));
          return;
        default:
          node.children.forEach(
              child => walk(child, pinned || node.kind === 'pinned', group));
      }
    };
    walk(this.root_, false);
    return rows;
  }

  // Internals -----------------------------------------------------------------

  private insert_(node: Node, position: Position) {
    this.index_(node);
    this.place_(node, position);
  }

  // The parent is the last component of the position's path; an empty path
  // means the root.
  private place_(node: Node, position: Position) {
    const components = position.path.components;
    const parent = components.length ?
        this.nodes_.get(components[components.length - 1]!) :
        this.root_;
    if (!parent) {
      return;
    }
    const index = Math.min(position.index, parent.children.length);
    parent.children.splice(index, 0, node);
    this.parents_.set(node.id, parent);
  }

  private index_(node: Node, parent?: Node) {
    this.nodes_.set(node.id, node);
    if (node.kind === 'split') {
      this.splitNodes_.add(node);
    }
    if (parent) {
      this.parents_.set(node.id, parent);
    }
    node.children.forEach(child => this.index_(child, node));
  }

  private unindex_(node: Node) {
    this.nodes_.delete(node.id);
    if (node.kind === 'split') {
      this.splitNodes_.delete(node);
    }
    this.parents_.delete(node.id);
    node.children.forEach(child => this.unindex_(child));
  }
}

// Takes `node` out of its parent's children in place: closing or moving
// thousands of tabs in one batch must not copy the list for each one (#835).
function detach(parent: Node, node: Node) {
  const i = parent.children.indexOf(node);
  if (i !== -1) {
    parent.children.splice(i, 1);
  }
}

function countTabs(node: Node): number {
  return node.children.reduce(
      (count, child) => count + (child.kind === 'tab' ? 1 : countTabs(child)),
      0);
}
