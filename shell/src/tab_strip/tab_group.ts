// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import '//resources/cr_elements/cr_icon/cr_icon.js';
import '//resources/cr_elements/icons.html.js';

import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {TabGroupVisualData} from '/tab_strip_api/tab_strip_api_data_model.mojom-webui.js';

import {Color} from '../tab_group_types.mojom-webui.js';

import {getCss} from './tab_group.css.js';
import {getHtml} from './tab_group.html.js';

export interface GroupColorInfo {
  color: Color;
  cssName: string;
  label: string;
}

export const GROUP_COLORS: readonly GroupColorInfo[] = [
  {color: Color.kGrey, cssName: 'grey', label: 'Grey'},
  {color: Color.kBlue, cssName: 'blue', label: 'Blue'},
  {color: Color.kRed, cssName: 'red', label: 'Red'},
  {color: Color.kYellow, cssName: 'yellow', label: 'Yellow'},
  {color: Color.kGreen, cssName: 'green', label: 'Green'},
  {color: Color.kPink, cssName: 'pink', label: 'Pink'},
  {color: Color.kPurple, cssName: 'purple', label: 'Purple'},
  {color: Color.kCyan, cssName: 'cyan', label: 'Cyan'},
  {color: Color.kOrange, cssName: 'orange', label: 'Orange'},
];

const colorMap =
    new Map<Color, string>(GROUP_COLORS.map(c => [c.color, c.cssName]));

// The CSS name of a group colour, e.g. 'blue' for --koan-group-blue.
export function groupColorName(color: Color): string {
  return colorMap.get(color) ?? 'grey';
}

export class TabGroupElement extends CrLitElement {
  static get is() {
    return 'webui-browser-tab-group';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      collectionId: {type: String},
      groupData: {type: Object},
      tabCount: {type: Number},
      collapsed: {type: Boolean, reflect: true},
      // An agent drives a tab in the group.
      agent: {type: Boolean, reflect: true},
      // The header is the tab list's one Tab stop (roving tabindex,
      // tab_strip.ts).
      focusable: {type: Boolean},
      menuOpen: {type: Boolean, reflect: true, attribute: 'menu-open'},
    };
  }

  accessor collectionId: string = '';
  accessor groupData: TabGroupVisualData = {
    title: '',
    color: Color.kGrey,
    isCollapsed: false,
  };
  accessor tabCount: number = 0;
  accessor collapsed: boolean = false;
  accessor agent: boolean = false;
  accessor focusable: boolean = false;
  accessor menuOpen: boolean = false;

  constructor() {
    super();
    this.addEventListener('contextmenu', this.onContextMenu_.bind(this));
  }

  private onContextMenu_(e: MouseEvent) {
    e.preventDefault();
    e.stopPropagation();
    this.fire('group-menu', {
      id: this.collectionId,
      x: e.clientX,
      y: e.clientY,
      focusName: false,
    });
  }

  override focus(options?: FocusOptions) {
    this.shadowRoot.querySelector<HTMLElement>('#header')?.focus(options);
  }

  // A click on the header collapses or expands the group.
  protected onClick_() {
    this.fire('group-toggle', {id: this.collectionId});
  }

  protected onMoreMousedown_(e: MouseEvent) {
    e.stopPropagation();
  }

  protected onMoreClick_(e: MouseEvent) {
    e.stopPropagation();
    const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
    this.fire('group-menu', {
      id: this.collectionId,
      anchor: rect,
      focusName: true,
    });
  }

  protected get colorName_(): string {
    const color = colorMap.get(this.groupData.color);
    if (color === undefined) {
      throw Error('Undefined color id');
    }
    return color;
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);

    if (changedProperties.has('groupData')) {
      this.collapsed = this.groupData.isCollapsed;
      const colorName = this.colorName_;
      this.style.setProperty(
          '--tab-group-color', `var(--koan-group-${colorName})`);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'webui-browser-tab-group': TabGroupElement;
  }
}

customElements.define(TabGroupElement.is, TabGroupElement);
