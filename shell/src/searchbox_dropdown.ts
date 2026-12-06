// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Koan: upstream's cr-searchbox-dropdown (selection, groups, sides: all its
// behaviour) drawing Koan's rows (searchbox_match.ts) with a keyed list, so
// a result that is still there after the next key keeps its row, its favicon
// and its DOM; only what changed is touched. The template is upstream's
// otherwise.

import './searchbox_match.js';

import {SearchboxDropdownElement} from '//resources/cr_components/searchbox/searchbox_dropdown.js';
import {getCss as getUpstreamCss} from '//resources/cr_components/searchbox/searchbox_dropdown.css.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import type {AutocompleteMatch} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';
import {SideType} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';

import {getHtml} from './searchbox_dropdown.html.js';
import type {KoanSearchboxMatchElement} from './searchbox_match.js';
import {retagSearchboxCss} from './searchbox_match.js';

let styles: CSSStyleSheet[]|null = null;

export class KoanSearchboxDropdownElement extends SearchboxDropdownElement {
  static override get is() {
    return 'koan-searchbox-dropdown';
  }

  static override get styles() {
    return styles ??= retagSearchboxCss(getUpstreamCss());
  }

  override render() {
    return getHtml.bind(this)();
  }

  // A row's identity across results. A page is its address (and how often it
  // came before in this result), so a page still listed after the next key
  // keeps its row and its favicon. A search's address holds the query, which
  // every key changes, so searches are the n-th search instead: their rows
  // are reused in order rather than built again (building a row costs more
  // than updating its text).
  private keys_: WeakMap<AutocompleteMatch, string> = new WeakMap();
  private rows_: KoanSearchboxMatchElement[] = [];

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties);
    if (changedProperties.has('result')) {
      const seen = new Map<string, number>();
      for (const match of this.result?.matches ?? []) {
        const id = match.isSearchType ? 'search' : match.destinationUrl;
        const count = seen.get(id) ?? 0;
        seen.set(id, count + 1);
        this.keys_.set(match, `${id}#${count}`);
      }
    }
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    this.rows_ = [...this.shadowRoot.querySelectorAll('koan-searchbox-match')];
  }

  // Upstream's, over Koan's rows (upstream collects cr-searchbox-match).
  override get selectableMatchElements() {
    return this.rows_.filter(
        row => row.sideType === SideType.kDefaultPrimary ||
            this.sideTypes_().includes(SideType.kSecondary)) as
        unknown as SearchboxDropdownElement['selectableMatchElements'];
  }

  protected matchKey_(match: AutocompleteMatch): string {
    return this.keys_.get(match) ?? '';
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-searchbox-dropdown': KoanSearchboxDropdownElement;
  }
}

customElements.define(
    KoanSearchboxDropdownElement.is, KoanSearchboxDropdownElement);
