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

const colorMap = new Map<Color, string>([
  [Color.kGrey, 'grey'],
  [Color.kBlue, 'blue'],
  [Color.kRed, 'red'],
  [Color.kYellow, 'yellow'],
  [Color.kGreen, 'green'],
  [Color.kPink, 'pink'],
  [Color.kPurple, 'purple'],
  [Color.kCyan, 'cyan'],
  [Color.kOrange, 'orange'],
]);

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

  override focus(options?: FocusOptions) {
    this.shadowRoot.querySelector<HTMLElement>('#header')?.focus(options);
  }

  // A click on the header collapses or expands the group.
  protected onClick_() {
    this.fire('group-toggle', {id: this.collectionId});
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
