// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Koan: a fork of upstream's cr-searchbox-match
// (ui/webui/resources/cr_components/searchbox/searchbox_match.ts at the
// pinned Chromium), for the URL bar's result rows. Upstream turns each row's
// text into HTML and runs it through sanitizeInnerHtml on every result
// update, twice per row; at 2-3 updates per key that was the biggest cost of
// typing (#740, .agents/notes/findings/omnibox-latency-2026-12-05.md). Here the
// text's fragments are Lit bindings: no HTML, no sanitizer, and a row whose
// text didn't change touches no DOM. Everything else (the DOM, ids,
// attributes, events and page handler calls) is upstream's, and so is the
// CSS, so upstream's look applies unchanged. Keep it that way: diff against
// upstream's file when Chromium updates.

import '//resources/cr_components/searchbox/searchbox_icon.js';
import '//resources/cr_components/searchbox/searchbox_action.js';
import '//resources/cr_elements/cr_icon_button/cr_icon_button.js';

import {createAutocompleteMatch} from '//resources/cr_components/search/autocomplete_match_utils.js';
import {SearchboxBrowserProxy} from '//resources/cr_components/searchbox/searchbox_browser_proxy.js';
import {getCss as getUpstreamCss} from '//resources/cr_components/searchbox/searchbox_match.css.js';
import {kDefaultSelection} from '//resources/cr_components/searchbox/searchbox_match.js';
import {mojoTimeTicks} from '//resources/cr_components/searchbox/utils.js';
import {loadTimeData} from '//resources/js/load_time_data.js';
import type {CSSResultGroup, PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import {NavigationPredictor} from '//resources/mojo/components/omnibox/browser/omnibox.mojom-webui.js';
import type {AutocompleteMatch, OmniboxPopupSelection, PageHandlerInterface} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';
import {KeywordActivationMethod, KeywordType, SelectionLineState, SideType} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';
import type {FormattedString} from '//resources/mojo/components/omnibox/browser/suggest_template_info.mojom-webui.js';
import {ActionIconType, ColorType, SecondaryTextPlacement} from '//resources/mojo/components/omnibox/browser/suggest_template_info.mojom-webui.js';

import {getHtml} from './searchbox_match.html.js';

const ENTITY_MATCH_TYPE: string = 'search-suggest-entity';

type ActionEvent = CustomEvent<{
  event: PointerEvent | KeyboardEvent,
  actionIndex: number,
}>;

// One styled run of a row's text: upstream's <span class="...">.
export interface TextRun {
  text: string;
  classes: string;
}

// Upstream's CSS names its own element in selectors
// (`:host-context(cr-searchbox-match[selected])`, the dropdown's
// `cr-searchbox-match {...}`). The same rules, naming this element instead.
export function retagSearchboxCss(styles: CSSResultGroup): CSSStyleSheet[] {
  const sheets: CSSStyleSheet[] = [];
  const add = (group: CSSResultGroup) => {
    if (Array.isArray(group)) {
      group.forEach(add);
      return;
    }
    const text = group instanceof CSSStyleSheet ?
        [...group.cssRules].map(rule => rule.cssText).join('\n') :
        (group as {cssText: string}).cssText;
    const sheet = new CSSStyleSheet();
    sheet.replaceSync(
        text.replace(/(?<![\w-])cr-searchbox-match(?![\w-])/g,
                     'koan-searchbox-match'));
    sheets.push(sheet);
  };
  add(styles);
  return sheets;
}

// The shape of the URL bar's rows: square on the left and a pill on the
// right in upstream's look; plain rounded rows here, like the sidebar's tabs,
// with the selection shown by its fill alone. Colours stay in app.css
// (#addressBox), where they map to the theme.
const koanRowSheet = new CSSStyleSheet();
koanRowSheet.replaceSync(`
  :host {
    container-type: inline-size;
  }
  :host(:not([is-lens-searchbox_])) .container:not(.actions) {
    margin-inline-end: 0;
    border-radius: var(--koan-radius-row);
    transition: background-color var(--koan-dur-fast) var(--koan-ease-out);
  }
  :host([selected]) .container:not(.actions) {
    box-shadow: inset 0 0 0 1px var(--koan-state-selected-border);
  }
  /* The query keeps its room in a narrow row; the description ("- Microsoft
     Bing Search") is cut first. Title-and-URL rows with an action chip give
     #primaryText priority so titles stay readable while the URL shrinks. */
  #primaryText {
    flex-shrink: 0;
    max-width: 100%;
  }
  :host([has-action]) #text-container,
  :host([has-action]) #suggestion {
    flex: 1 1 auto;
    min-width: 0;
  }
  :host([has-action]) .actions.container {
    flex-grow: 0;
  }
  :host([has-action]:not([secondary-text-placement='below-primary-text']))
      #primaryText {
    flex: 0 1 auto;
    min-width: 10ch;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  :host([has-action]:not([secondary-text-placement='below-primary-text']))
      #secondaryText {
    flex: 1 3 0%;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  /* Entity rows without a loaded thumbnail still keep clean vertical rhythm
     and a theme-aware fallback search icon so text doesn't float over an empty
     column. */
  :host([is-entity-suggestion]) .container:not(.actions) {
    padding-block: 4px;
  }
  #iconWrap {
    position: relative;
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }
  #entityFallbackIcon {
    position: absolute;
    inset: 50% auto auto 50%;
    width: 16px;
    height: 16px;
    transform: translate(-50%, -50%);
    background-color: var(--color-searchbox-search-icon-background,
        var(--color-searchbox-results-icon));
    -webkit-mask: url(//resources/images/icon_search.svg) no-repeat center / contain;
    pointer-events: none;
  }
  /* Soft Arc-style "Switch to this tab" action pill. */
  cr-searchbox-action {
    --cr-searchbox-action-height: 24px;
    flex-shrink: 0;
    white-space: nowrap;
    background-color: var(--koan-surface-well);
    box-shadow: inset 0 0 0 1px var(--koan-border-subtle);
    border-radius: 6px;
    transition: background-color var(--koan-dur-fast) var(--koan-ease-out),
        box-shadow var(--koan-dur-fast) var(--koan-ease-out);
  }
  :host([selected]) cr-searchbox-action {
    background-color: var(--koan-surface-active);
    box-shadow: inset 0 0 0 1px var(--koan-border-default);
  }
  cr-searchbox-action:hover {
    background-color: var(--koan-surface-active-hover);
    box-shadow: inset 0 0 0 1px var(--koan-border-default);
  }
  @container (max-width: 560px) {
    cr-searchbox-action {
      font-size: 11px;
    }
  }
  @container (max-width: 480px) {
    :host([has-action]) #separator,
    :host([has-action]) #secondaryText {
      display: none;
    }
  }
  @container (max-width: 300px) {
    :host([has-action]) #actions-container {
      display: none;
    }
  }
  /* Upstream shows it with a more specific selector. */
  #focusIndicator {
    display: none !important;
  }
`);

let styles: CSSStyleSheet[]|null = null;

// Displays an autocomplete match.
export class KoanSearchboxMatchElement extends CrLitElement {
  static get is() {
    return 'koan-searchbox-match';
  }

  static override get styles() {
    return styles ??= [...retagSearchboxCss(getUpstreamCss()), koanRowSheet];
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      ariaLabel: {
        type: String,
        reflect: true,
      },

      hasAction: {
        type: Boolean,
        reflect: true,
      },

      showSecondaryTextOnlyOnSelection: {
        type: Boolean,
        reflect: true,
      },

      hasImage: {
        type: Boolean,
        reflect: true,
      },

      hasKeywordChip: {
        type: Boolean,
        reflect: true,
      },

      isEntitySuggestion: {
        type: Boolean,
        reflect: true,
      },

      match: {type: Object},

      secondaryTextPlacement: {
        type: String,
        reflect: true,
        attribute: 'secondary-text-placement',
      },

      selection: {type: Object},
      matchIndex: {type: Number},

      showThumbnail: {
        type: Boolean,
        reflect: true,
      },

      showEllipsis: {type: Boolean},
      sideType: {type: Number},
      virtualFocusEnabled: {type: Boolean},
      resultSequenceId: {type: Number},

      secondaryTextIsUrl_: {
        type: Boolean,
        reflect: true,
      },

      isTopChromeSearchbox_: {
        type: Boolean,
        reflect: true,
      },

      isLensSearchbox_: {
        type: Boolean,
        reflect: true,
      },

      forceHideEllipsis_: {type: Boolean},
      primaryText_: {type: Array},
      secondaryText_: {type: Array},

      enableCsbMotionTweaks_: {
        type: Boolean,
        reflect: true,
      },

      removeButtonAriaLabel_: {type: String},
      removeButtonTitle_: {type: String},
      separatorText_: {type: String},
      tailSuggestPrefix_: {type: String},
      entityImageLoaded_: {state: true, type: Boolean},
    };
  }

  override accessor ariaLabel: string = '';
  accessor hasAction: boolean = false;
  accessor showSecondaryTextOnlyOnSelection: boolean = false;
  accessor hasImage: boolean = false;
  accessor hasKeywordChip: boolean = false;
  accessor isEntitySuggestion: boolean = false;
  accessor match: AutocompleteMatch = createAutocompleteMatch();
  accessor secondaryTextPlacement: string = 'in-front-of-primary-text';
  accessor selection: OmniboxPopupSelection = kDefaultSelection;
  accessor matchIndex: number = -1;
  accessor sideType: SideType = SideType.kDefaultPrimary;
  accessor showThumbnail: boolean = false;
  accessor showEllipsis: boolean = false;
  accessor virtualFocusEnabled: boolean = false;
  accessor resultSequenceId: number = 0;
  protected accessor secondaryTextIsUrl_: boolean = false;
  protected accessor isTopChromeSearchbox_: boolean =
      loadTimeData.getBoolean('isTopChromeSearchbox');
  protected accessor isLensSearchbox_: boolean =
      loadTimeData.getBoolean('isLensSearchbox');
  protected accessor forceHideEllipsis_: boolean =
      loadTimeData.getBoolean('forceHideEllipsis');
  // Koan: the text as styled runs (upstream: sanitized HTML strings).
  protected accessor primaryText_: TextRun[] = [];
  protected accessor secondaryText_: TextRun[] = [];
  protected accessor enableCsbMotionTweaks_: boolean =
      loadTimeData.getBoolean('enableCsbMotionTweaks');
  protected accessor removeButtonAriaLabel_: string = '';
  protected accessor removeButtonTitle_: string =
      loadTimeData.getString('removeSuggestion');
  protected accessor separatorText_: string = '';
  protected accessor tailSuggestPrefix_: string = '';
  protected accessor entityImageLoaded_: boolean = false;

  private pageHandler_: PageHandlerInterface;
  private iconImg_: HTMLImageElement|null = null;

  constructor() {
    super();
    this.pageHandler_ = SearchboxBrowserProxy.getInstance().handler;
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.iconImg_) {
      this.iconImg_.removeEventListener('load', this.onEntityImageLoad_);
      this.iconImg_.removeEventListener('error', this.onEntityImageError_);
      this.iconImg_ = null;
    }
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties);

    if (changedProperties.has('match')) {
      this.ariaLabel = this.match.a11yLabel;
      this.primaryText_ = this.runsFor_(
          this.primaryText_, this.match.suggestTemplate.primaryText);
      this.secondaryText_ = this.runsFor_(
          this.secondaryText_, this.match.suggestTemplate.secondaryText);
      this.hasAction = this.match.actions?.length > 0;
      this.hasKeywordChip = this.match.keywordModel?.type === KeywordType.kChip;
      this.hasImage = !!this.match.suggestTemplate.image?.url;
      this.entityImageLoaded_ = false;
      this.showSecondaryTextOnlyOnSelection =
          this.match.showSecondaryTextOnlyOnSelection;
      this.isEntitySuggestion = this.match.type === ENTITY_MATCH_TYPE;
      this.secondaryTextPlacement = this.computeSecondaryTextPlacement_();
      this.secondaryTextIsUrl_ = this.match.secondaryTextIsUrl;
      this.removeButtonAriaLabel_ = this.match.removeButtonA11yLabel;
      this.separatorText_ =
          this.match.suggestTemplate.secondaryText?.text ?
          loadTimeData.getString('searchboxSeparator') :
          '';
      this.tailSuggestPrefix_ = this.computeTailSuggestPrefix_();
      this.selection = kDefaultSelection;
    }

    const changedPrivateProperties =
        changedProperties as Map<PropertyKey, unknown>;

    if (changedProperties.has('showThumbnail') ||
        changedPrivateProperties.has('isLensSearchbox_') ||
        changedPrivateProperties.has('forceHideEllipsis_')) {
      this.showEllipsis =
          !(this.isLensSearchbox_ && this.forceHideEllipsis_) &&
          this.showThumbnail;
    }
  }

  override firstUpdated() {
    this.addEventListener('click', (event) => this.onMatchClick_(event));
    this.addEventListener('auxclick', (event) => this.onMatchClick_(event));
    this.addEventListener('focusin', () => this.onMatchFocusin_());
    this.addEventListener(
        'mousedown', (event) => this.onMatchMouseDown_(event));
    this.bindEntityImage_();
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    if (changedProperties.has('match') && this.hasImage) {
      this.checkEntityImage_();
    }
  }

  private onEntityImageLoad_ = () => {
    this.syncEntityImageLoaded_();
  };

  private onEntityImageError_ = () => {
    this.entityImageLoaded_ = false;
  };

  private syncEntityImageLoaded_() {
    const img = this.iconImg_;
    this.entityImageLoaded_ = !!img && this.hasImage && !img.hidden &&
        !!img.getAttribute('src') && img.complete && img.naturalWidth > 0;
  }

  private async bindEntityImage_() {
    const icon = this.shadowRoot.querySelector<CrLitElement>('#icon');
    if (!icon) {
      return;
    }
    await icon.updateComplete;
    if (!this.isConnected || this.iconImg_) {
      return;
    }
    const img = icon.shadowRoot?.querySelector<HTMLImageElement>('#image');
    if (!img) {
      return;
    }
    this.iconImg_ = img;
    img.addEventListener('load', this.onEntityImageLoad_);
    img.addEventListener('error', this.onEntityImageError_);
    this.syncEntityImageLoaded_();
  }

  private async checkEntityImage_() {
    if (!this.iconImg_) {
      await this.bindEntityImage_();
      return;
    }
    const icon = this.shadowRoot.querySelector<CrLitElement>('#icon');
    await icon?.updateComplete;
    if (this.isConnected) {
      this.syncEntityImageLoaded_();
    }
  }

  //============================================================================
  // Event handlers (upstream's)
  //============================================================================

  protected onKeywordExecuteAction_(e: ActionEvent) {
    const event = e.detail.event as PointerEvent;
    this.fire(
        'keyword-click', {match: this.match, matchIndex: this.matchIndex});
    this.pageHandler_.activateKeyword(
        this.matchIndex, this.match.destinationUrl, mojoTimeTicks(Date.now()),
        event.pointerType === 'mouse' ? KeywordActivationMethod.kClick :
                                        KeywordActivationMethod.kTap);
  }

  protected onExecuteAction_(e: ActionEvent) {
    const event = e.detail.event;
    this.pageHandler_.executeAction(
        this.matchIndex, e.detail.actionIndex, this.match.destinationUrl,
        mojoTimeTicks(Date.now()), (event as MouseEvent).button || 0,
        event.altKey, event.ctrlKey, event.metaKey, event.shiftKey);
  }

  private onMatchClick_(e: MouseEvent) {
    if (e.button > 1) {
      return;
    }

    e.preventDefault();
    e.stopPropagation();

    if (this.match.keywordModel?.type === KeywordType.kInstant) {
      this.fire(
          'keyword-click', {match: this.match, matchIndex: this.matchIndex});
      this.pageHandler_.activateKeyword(
          this.matchIndex, this.match.destinationUrl, mojoTimeTicks(Date.now()),
          e.button === 0 ? KeywordActivationMethod.kClick :
                           KeywordActivationMethod.kTap);
      return;
    }

    this.pageHandler_.openAutocompleteMatch(
        this.resultSequenceId, this.matchIndex, this.match.destinationUrl,
        /*areMatchesShowing=*/ true,
        /*mouseButton=*/ e.button || 0, {
          altKey: e.altKey,
          ctrlKey: e.ctrlKey,
          metaKey: e.metaKey,
          shiftKey: e.shiftKey,
        },
        /*viaKeyboard=*/ false);

    // Duplicates the logic in `ui::DispositionFromClick()`.
    const backgroundTab = (e.metaKey || e.ctrlKey) && e.shiftKey;
    if (!backgroundTab) {
      this.fire('match-click');
    }
  }

  private onMatchFocusin_() {
    this.fire('match-focusin', this.matchIndex);
  }

  private onMatchMouseDown_(e: MouseEvent) {
    if (this.virtualFocusEnabled ||
        this.match.keywordModel?.type === KeywordType.kInstant) {
      e.preventDefault();
    }
    this.pageHandler_.onNavigationLikely(
        this.matchIndex, this.match.destinationUrl,
        NavigationPredictor.kMouseDown);
  }

  protected onRemoveButtonClick_(e: MouseEvent) {
    if (e.button !== 0) {
      return;
    }

    e.preventDefault();
    e.stopPropagation();

    this.fire('match-remove', this.matchIndex);
    this.pageHandler_.deleteAutocompleteMatch(
        this.matchIndex, this.match.destinationUrl);
  }

  protected onRemoveButtonMousedown_(e: Event) {
    e.preventDefault();
  }

  //============================================================================
  // Helpers
  //============================================================================

  // Koan: upstream's renderFormattedString_(), as runs instead of HTML. Each
  // fragment styles the text from its `startIndex` up to the next fragment's,
  // or to the end. The previous runs are kept when they are equal, so an
  // unchanged row doesn't re-render its text.
  private runsFor_(previous: TextRun[], formatted?: FormattedString|null):
      TextRun[] {
    const runs: TextRun[] = [];
    if (formatted) {
      const {text, fragments} = formatted;
      if (fragments.length === 0) {
        runs.push({text, classes: ''});
      } else {
        const first = fragments[0]!;
        if (first.startIndex > 0) {
          runs.push({text: text.substring(0, first.startIndex), classes: ''});
        }
        fragments.forEach((fragment, index) => {
          const end = index + 1 < fragments.length ?
              fragments[index + 1]!.startIndex :
              text.length;
          const classes = [];
          switch (fragment.color) {
            case ColorType.kSuggestQueryText:
              classes.push('suggest-query-text');
              break;
            case ColorType.kSuggestHintText:
              classes.push('suggest-hint-text');
              break;
            case ColorType.kSuggestActionHigh:
              classes.push('suggest-action-high');
              break;
            default:
              break;
          }
          if (fragment.isBolded) {
            classes.push('bolded');
          }
          runs.push({
            text: text.substring(fragment.startIndex, end),
            classes: classes.join(' '),
          });
        });
      }
    }
    const same = runs.length === previous.length &&
        runs.every(
            (run, i) => run.text === previous[i]!.text &&
                run.classes === previous[i]!.classes);
    return same ? previous : runs;
  }

  private computeSecondaryTextPlacement_(): string {
    if (!this.isTopChromeSearchbox_ &&
        this.match.suggestTemplate.secondaryTextPlacement ===
            SecondaryTextPlacement.kBelowPrimaryText) {
      return 'below-primary-text';
    }
    return 'in-front-of-primary-text';
  }

  private computeTailSuggestPrefix_(): string {
    const prefix = this.match.tailSuggestCommonPrefix;
    if (!prefix) {
      return '';
    }
    // Spans collapse trailing white space, and the prefix always ends with
    // one.
    if (prefix.slice(-1) === ' ') {
      return prefix.slice(0, -1) + ' ';
    }
    return prefix;
  }

  protected getFocusIndicatorCssClass_(): string {
    return this.selection.line === this.matchIndex &&
            this.selection.state !== SelectionLineState.kNormal &&
            this.match.keywordModel?.type !== KeywordType.kInstant ?
        'selected-within' :
        '';
  }

  protected getKeywordCssClass_(): string {
    return this.selection.line === this.matchIndex &&
            this.selection.state === SelectionLineState.kKeywordMode ?
        'selected' :
        '';
  }

  protected getActionCssClass_(actionIndex: number): string {
    return this.selection.line === this.matchIndex &&
            this.selection.state === SelectionLineState.kFocusedButtonAction &&
            this.selection.actionIndex === actionIndex ?
        'selected' :
        '';
  }

  protected getRemoveCssClass_(): string {
    return this.selection.line === this.matchIndex &&
            this.selection.state ===
                SelectionLineState.kFocusedButtonRemoveSuggestion ?
        'selected' :
        '';
  }

  protected getActionIconClass_(): string {
    switch (this.match.suggestTemplate.actionIcon) {
      case ActionIconType.kBlueDot:
        return 'blue-dot';
      default:
        return '';
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-searchbox-match': KoanSearchboxMatchElement;
  }
}

customElements.define(
    KoanSearchboxMatchElement.is, KoanSearchboxMatchElement);
