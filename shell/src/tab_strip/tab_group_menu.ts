// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Editor and context menu popover for a tab group: live rename, 9-colour
// picker, and group actions (new tab, collapse/expand, ungroup, close).

import '//resources/cr_elements/cr_icon/cr_icon.js';
import '//resources/cr_elements/icons.html.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {placePopover} from '../popover_place.js';
import type {PopoverAnchor} from '../popover_place.js';
import type {Color} from '../tab_group_types.mojom-webui.js';

import {GROUP_COLORS} from './tab_group.js';
import {getCss} from './tab_group_menu.css.js';
import {getHtml} from './tab_group_menu.html.js';

export interface TabGroupMenuElement {
  $: {
    actions: HTMLElement,
    card: HTMLElement,
    name: HTMLInputElement,
  };
}

export interface TabGroupMenuTarget {
  id: string;
  title: string;
  color: Color;
  isCollapsed: boolean;
  tabCount: number;
}

export class TabGroupMenuElement extends CrLitElement {
  static get is() {
    return 'koan-tab-group-menu';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      group_: {state: true, type: Object},
      name_: {state: true, type: String},
    };
  }

  protected accessor group_: TabGroupMenuTarget|null = null;
  protected accessor name_: string = '';

  private open_ = false;
  private openGen_ = 0;

  get openGroupId(): string {
    return this.open_ ? (this.group_?.id ?? '') : '';
  }

  isOpen(): boolean {
    return this.open_ && this.$.card?.matches(':popover-open') === true;
  }

  async open(
      group: TabGroupMenuTarget, anchor: PopoverAnchor,
      options: {focusName?: boolean, gap?: number} = {}) {
    const gen = ++this.openGen_;
    this.group_ = group;
    this.name_ = group.title;
    this.open_ = true;
    await this.updateComplete;
    if (gen !== this.openGen_ || !this.open_) {
      return;
    }
    const card = this.$.card;
    if (!card.matches(':popover-open')) {
      card.showPopover();
    }
    placePopover(card, anchor, {gap: options.gap ?? 4});
    if (options.focusName) {
      this.$.name.focus();
      this.$.name.select();
    } else {
      this.$.actions.querySelector<HTMLElement>('button')?.focus();
    }
  }

  sync(group: TabGroupMenuTarget|null) {
    if (!this.open_ && !this.$.card?.matches(':popover-open')) {
      return;
    }
    if (!group) {
      this.close();
      return;
    }
    this.group_ = group;
    if (this.shadowRoot.activeElement !== this.$.name) {
      this.name_ = group.title;
    }
  }

  close() {
    this.open_ = false;
    ++this.openGen_;
    if (this.$.card?.matches(':popover-open')) {
      this.$.card.hidePopover();
    }
  }

  protected isColorSelected_(color: Color): boolean {
    return this.group_?.color === color;
  }

  protected colorTabIndex_(color: Color): number {
    if (!this.group_) {
      return color === GROUP_COLORS[0]!.color ? 0 : -1;
    }
    return this.group_.color === color ? 0 : -1;
  }

  protected toggleLabel_(): string {
    return this.group_?.isCollapsed ? 'Expand group' : 'Collapse group';
  }

  private selectColor_(color: Color) {
    if (!this.group_ || this.group_.color === color) {
      return;
    }
    this.group_ = {...this.group_, color};
    this.fire('group-update-color', {id: this.group_.id, color});
  }

  protected onNameInput_(e: Event) {
    const title = (e.target as HTMLInputElement).value;
    this.name_ = title;
    if (this.group_) {
      this.group_ = {...this.group_, title};
      this.fire('group-update-title', {id: this.group_.id, title});
    }
  }

  protected onNameKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      e.preventDefault();
      this.close();
    }
  }

  protected onSwatchClick_(e: Event) {
    const color = Number((e.currentTarget as HTMLElement).dataset['color']) as
        Color;
    this.selectColor_(color);
  }

  protected onColorsKeydown_(e: KeyboardEvent) {
    const swatches =
        [...this.shadowRoot.querySelectorAll<HTMLButtonElement>('.swatch')];
    if (!swatches.length) {
      return;
    }
    const at =
        swatches.indexOf(this.shadowRoot.activeElement as HTMLButtonElement);
    let next = -1;
    if (e.key === 'ArrowRight' || e.key === 'ArrowDown') {
      next = at === -1 ? 0 : (at + 1) % swatches.length;
    } else if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') {
      next = at === -1 ? swatches.length - 1 :
                         (at - 1 + swatches.length) % swatches.length;
    } else if (e.key === 'Home') {
      next = 0;
    } else if (e.key === 'End') {
      next = swatches.length - 1;
    }
    if (next === -1) {
      return;
    }
    e.preventDefault();
    const target = swatches[next]!;
    target.focus();
    this.selectColor_(Number(target.dataset['color']) as Color);
  }

  protected onActionsKeydown_(e: KeyboardEvent) {
    const buttons = [
      ...this.$.actions.querySelectorAll<HTMLButtonElement>('button'),
    ];
    if (!buttons.length) {
      return;
    }
    const at =
        buttons.indexOf(this.shadowRoot.activeElement as HTMLButtonElement);
    let next = -1;
    if (e.key === 'ArrowDown') {
      next = at === -1 ? 0 : (at + 1) % buttons.length;
    } else if (e.key === 'ArrowUp') {
      next = at === -1 ? buttons.length - 1 :
                         (at - 1 + buttons.length) % buttons.length;
    } else if (e.key === 'Home') {
      next = 0;
    } else if (e.key === 'End') {
      next = buttons.length - 1;
    }
    if (next !== -1) {
      e.preventDefault();
      buttons[next]!.focus();
    }
  }

  protected onActionClick_(e: Event) {
    const action = (e.currentTarget as HTMLElement).dataset['action'];
    const id = this.group_?.id;
    this.close();
    if (!id || !action) {
      return;
    }
    switch (action) {
      case 'new-tab':
        this.fire('group-new-tab', {id});
        break;
      case 'toggle':
        this.fire('group-toggle', {id});
        break;
      case 'ungroup':
        this.fire('group-ungroup', {id});
        break;
      case 'close':
        this.fire('group-close', {id});
        break;
    }
  }

  protected onCardToggle_(e: ToggleEvent) {
    if (e.newState === 'closed') {
      this.open_ = false;
      this.group_ = null;
      this.fire('koan-popover-closed');
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-tab-group-menu': TabGroupMenuElement;
  }
}

customElements.define(TabGroupMenuElement.is, TabGroupMenuElement);
