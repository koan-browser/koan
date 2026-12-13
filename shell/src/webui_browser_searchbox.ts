// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './searchbox_dropdown.js';
import '//resources/cr_components/searchbox/searchbox_input.js';

import {SearchboxBrowserProxy} from '//resources/cr_components/searchbox/searchbox_browser_proxy.js';
import type {SearchboxDropdownElement} from '//resources/cr_components/searchbox/searchbox_dropdown.js';
import type {SearchboxInputElement} from '//resources/cr_components/searchbox/searchbox_input.js';
import type {SearchboxMixinInterface} from '//resources/cr_components/searchbox/searchbox_mixin.js';
import {SearchboxMixin} from '//resources/cr_components/searchbox/searchbox_mixin.js';
import {I18nMixinLit} from '//resources/cr_elements/i18n_mixin_lit.js';
import {WebUiListenerMixinLit} from '//resources/cr_elements/web_ui_listener_mixin_lit.js';
import {loadTimeData} from '//resources/js/load_time_data.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import '//resources/cr_elements/cr_icon/cr_icon.js';

import type {AutocompleteResult, InputKeywordModel, PageCallbackRouter, PageHandlerInterface} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';
import {SelectionLineState} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';
import {mojoTimeTicks} from '//resources/cr_components/searchbox/utils.js';

// TODO(koan): commands move to Mojo with the core API (shell/AGENTS.md).
// eslint-disable-next-line no-restricted-imports
import {sendWithPromise} from '//resources/js/cr.js';

import type {CommandRanking, ScoredCommand} from './omnibox_commands.js';
import {isCommandsMode, matchCommands, passedOverCommands} from './omnibox_commands.js';
import {getCss} from './webui_browser_searchbox.css.js';
import {getHtml} from './webui_browser_searchbox.html.js';

export interface WebuiBrowserSearchboxElement {
  $: {
    input: SearchboxInputElement,
    inputWrapper: HTMLElement,
    matches: SearchboxDropdownElement,
  };
}

import {SearchboxSelectionMixin} from '//resources/cr_components/searchbox/searchbox_selection_mixin.js';

/**
 * An element that supports the (experimental) Unbounded Element API, which
 * renders the element into a separate OS window so that it can escape the
 * bounds of the browser window.
 */
interface UnboundedElement extends HTMLElement {
  showUnboundedElement(): Promise<void>;
  hideUnboundedElement(): Promise<void>;
}

/**
 * @return Whether the Unbounded Element API is available in this context.
 */
function isMac(): boolean {
  return navigator.userAgent.includes('Mac');
}

// The core's ranking JSON (load-time data); anything unreadable is empty.
function parseRanking(json: string): CommandRanking {
  try {
    const value = JSON.parse(json);
    return value && typeof value === 'object' ? value : {};
  } catch {
    return {};
  }
}

function isUnboundedSupported(): boolean {
  return 'showUnboundedElement' in HTMLElement.prototype;
}

const WebuiBrowserSearchboxElementBase = SearchboxMixin(
    SearchboxSelectionMixin(I18nMixinLit(WebUiListenerMixinLit(CrLitElement))));

export class WebuiBrowserSearchboxElement extends
    WebuiBrowserSearchboxElementBase implements SearchboxMixinInterface {
  override get isAimButtonVisible(): boolean {
    return false;
  }

  override get showContextEntrypoint(): boolean {
    return false;
  }

  override get virtualFocusEnabled(): boolean {
    return loadTimeData.valueExists('webuiBrowserVirtualFocusNavigation') &&
        loadTimeData.getBoolean('webuiBrowserVirtualFocusNavigation');
  }

  static get is() {
    return 'webui-browser-searchbox';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      placeholderText: {
        type: String,
        reflect: true,
        notify: true,
      },
      searchboxChromeRefreshTheming: {
        type: Boolean,
        reflect: true,
      },
      searchboxSteadyStateShadow: {
        type: Boolean,
        reflect: true,
      },
      searchboxIcon_: {type: String},
      searchboxVoiceSearchEnabled_: {
        type: Boolean,
        reflect: true,
      },
      searchboxLensSearchEnabled_: {
        type: Boolean,
        reflect: true,
      },
      useWebkitSearchIcons_: {
        type: Boolean,
        reflect: true,
      },
      unboundedSupported_: {type: Boolean},
      commands_: {type: Array},
      commandsAbove_: {type: Number},
      commandIndex_: {type: Number},
      commandsMode_: {
        type: Boolean,
        reflect: true,
        attribute: 'commands-mode',
      },
      commandsActive_: {
        type: Boolean,
        reflect: true,
        attribute: 'commands-active',
      },
      searchEngineName_: {type: String},
    };
  }

  accessor placeholderText: string = '';
  accessor searchboxChromeRefreshTheming: boolean =
      loadTimeData.getBoolean('searchboxCr23Theming');
  accessor searchboxSteadyStateShadow: boolean =
      loadTimeData.getBoolean('searchboxCr23SteadyStateShadow');
  protected accessor searchboxIcon_: string =
      loadTimeData.getString('searchboxDefaultIcon');
  protected accessor searchboxVoiceSearchEnabled_: boolean =
      loadTimeData.getBoolean('searchboxVoiceSearch');
  protected accessor searchboxLensSearchEnabled_: boolean =
      loadTimeData.getBoolean('searchboxLensSearch');
  protected accessor useWebkitSearchIcons_: boolean = false;

  // Koan: browser commands in the bar (omnibox_commands.ts). The rows shown,
  // how many of them (learned ones) go above Chrome's results, the one
  // selected (-1: the selection is in Chrome's results), whether the bar is in
  // commands mode (">"), and whether a command row holds the selection.
  protected accessor commands_: ScoredCommand[] = [];
  protected accessor commandsAbove_: number = 0;
  protected accessor commandIndex_: number = -1;
  protected accessor commandsMode_: boolean = false;
  protected accessor commandsActive_: boolean = false;
  // The default search engine's name, for the empty bar's text; the core
  // sends it again whenever it changes ("koan-search-engine").
  protected accessor searchEngineName_: string =
      loadTimeData.valueExists('koanSearchEngine') ?
      loadTimeData.getString('koanSearchEngine') :
      '';
  // The core's last word on which commands are enabled, asked for each time
  // the bar is focused; rows never wait for it.
  private commandStates_: Record<string, boolean> = {};
  // What the bar learned of command use: the core's profile pref, at load
  // and on every change ("koan-command-ranking"). Read when the text changes.
  private commandRanking_: CommandRanking = parseRanking(
      loadTimeData.valueExists('koanCommandRanking') ?
          loadTimeData.getString('koanCommandRanking') :
          '{}');
  // The text the shown commands were matched for.
  private commandsInput_: string = '';
  // A result waiting for the next frame, and whether this frame drew one
  // (onAutocompleteResultChanged).
  private pendingResult_: AutocompleteResult|null = null;
  private drewResultThisFrame_: boolean = false;
  protected isMac_: boolean = isMac();

  private pageHandler_: PageHandlerInterface;
  private callbackRouter_: PageCallbackRouter;
  private autocompleteResultChangedListenerId_: number|null = null;

  // Whether the Unbounded Element API is available. If so, `#inputWrapper`
  // (the input and the dropdown) is shown in a separate OS window while the
  // dropdown is visible, so that it can extend beyond the browser window.
  // Koan: the dropdown stays in the page. The bar floats over the page itself
  // when opened from the keyboard (app.ts), so no separate OS window is needed
  // (it also needed a compositing window manager for its transparent edge).
  protected accessor unboundedSupported_: boolean =
      isUnboundedSupported() && false;

  // Set when the platform requested an interactive dismissal of the unbounded
  // window and it was canceled (see `onInputWrapperBeforetoggle_()`). The
  // platform requests one for either:
  // - A pointer press (click or tap) outside of the unbounded window. Nothing
  //   needs to be done here: the press is still delivered to the page.
  // - An Escape key press. Some platforms consume the Escape keydown in that
  //   case (e.g. Aura), so the searchbox only sees the keyup, and the keydown
  //   needs to be replayed on keyup.
  private pendingInteractiveDismissal_: boolean = false;
  // Whether the searchbox received the (trusted) keydown of the current Escape
  // key press. Whether the platform consumes it is platform-specific: e.g. on
  // Aura the unbounded window consumes it, whereas on Mac the unbounded window
  // never becomes the key window, so the keydown is delivered to the page as
  // usual and the window is not dismissed. The keydown is only replayed if it
  // was not received, so that Escape is never handled twice.
  private escapeKeydownReceived_: boolean = false;
  private boundOnDocumentPointerdown_ = () => {
    this.pendingInteractiveDismissal_ = false;
  };

  constructor() {
    super();
    const browserProxy = SearchboxBrowserProxy.getInstance();
    this.pageHandler_ = browserProxy.handler;
    this.callbackRouter_ = browserProxy.callbackRouter;
  }

  override connectedCallback() {
    super.connectedCallback();
    this.autocompleteResultChangedListenerId_ =
        this.callbackRouter_.autocompleteResultChanged.addListener(
            this.onAutocompleteResultChanged.bind(this));
    this.addWebUiListener(
        'koan-search-engine',
        (engine: {name: string}) => this.searchEngineName_ = engine.name);
    this.addWebUiListener(
        'koan-command-ranking',
        (ranking: CommandRanking) => this.commandRanking_ = ranking);
    // A pointer press (click or tap) outside of the unbounded window requests
    // an interactive dismissal too. Clear the flag set for it once the press
    // reaches the page, so that it can't cause a later Escape keyup to be
    // replayed as a keydown.
    document.addEventListener(
        'pointerdown', this.boundOnDocumentPointerdown_, {capture: true});
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.autocompleteResultChangedListenerId_ !== null) {
      this.callbackRouter_.removeListener(
          this.autocompleteResultChangedListenerId_);
      this.autocompleteResultChangedListenerId_ = null;
    }
    document.removeEventListener(
        'pointerdown', this.boundOnDocumentPointerdown_, {capture: true});
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties);

    if (changedProperties.has('searchboxChromeRefreshTheming')) {
      this.useWebkitSearchIcons_ = this.searchboxChromeRefreshTheming;
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties);
    this.initialInputScrollHeight = this.$.input.scrollHeight;
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);

    if (changedProperties.has('dropdownIsVisible')) {
      // Runs after the dropdown has been (un)hidden in the DOM but before the
      // next frame is produced, so the unbounded window (if any) is sized to
      // include the dropdown.
      this.updateUnboundedWindow_();
    }
  }

  //========================================================================
  // Unbounded Element
  //========================================================================

  private getUnboundedWrapper_(): UnboundedElement {
    return this.$.inputWrapper as UnboundedElement;
  }

  private isUnboundedWindowShown_(): boolean {
    return this.unboundedSupported_ &&
        this.$.inputWrapper.matches(':unbounded');
  }

  /**
   * Shows `#inputWrapper` in a separate OS window only while the dropdown is
   * visible. When the dropdown is hidden, no separate window exists and
   * `#inputWrapper` is rendered as part of the browser window. Since
   * `#inputWrapper` is always `visibility: visible`, switching between the two
   * never produces a frame in which it is hidden.
   */
  private updateUnboundedWindow_() {
    if (!this.unboundedSupported_) {
      return;
    }
    const isShown = this.isUnboundedWindowShown_();
    if (this.dropdownIsVisible && !isShown) {
      this.getUnboundedWrapper_().showUnboundedElement().catch(
          err => this.handleUnboundedError_('showUnboundedElement', err));
    } else if (!this.dropdownIsVisible && isShown) {
      this.getUnboundedWrapper_().hideUnboundedElement().catch(
          err => this.handleUnboundedError_('hideUnboundedElement', err));
    }
  }

  private handleUnboundedError_(operation: string, err: unknown) {
    if (err instanceof DOMException && err.name === 'AbortError') {
      // Expected if the window was hidden before it finished showing (e.g.
      // the dropdown was opened and closed quickly).
      return;
    }
    console.error(`${operation} failed:`, err);
  }

  protected onInputWrapperBeforetoggle_(e: Event) {
    const toggleEvent = e as Event & {newState?: string};
    if (toggleEvent.newState !== 'closed') {
      return;
    }
    if (!e.cancelable) {
      // The unbounded window is closing and this can't be prevented. This is
      // the case for `hideUnboundedElement()`, which is only called once the
      // dropdown is already hidden. Otherwise, the platform is closing the
      // window regardless of the searchbox (e.g. depending on the platform,
      // when the user switches to another OS window). In that case,
      // `#inputWrapper` goes back to being rendered as part of the browser
      // window, where the dropdown would be clipped by the bounds of the
      // browser window, so hide the dropdown as if it were dismissed. Since
      // `#inputWrapper` is always `visibility: visible`, this doesn't flicker.
      // If the focus also leaves the searchbox, the regular focusout path
      // stops autocomplete as usual.
      this.dropdownIsVisible = false;
      return;
    }
    // Cancelable 'beforetoggle' events are fired for interactive dismissals
    // requested by the platform: an Escape key press or a pointer press (click
    // or tap) outside of the unbounded window. The visibility of the dropdown
    // (and therefore of the unbounded window) is owned by the searchbox, so
    // cancel the dismissal:
    // - For an outside press, the press is still delivered and closes the
    //   dropdown through the regular focusout path if focus leaves the
    //   searchbox.
    // - For Escape, if the keydown was consumed by the platform, it is replayed
    //   on the following keyup so that the searchbox can apply the omnibox
    //   Escape behavior (e.g. revert the selection to the default match first).
    e.preventDefault();
    this.pendingInteractiveDismissal_ = true;
  }

  protected onInputWrapperToggle_(e: Event) {
    const toggleEvent = e as Event & {newState?: string};
    if (toggleEvent.newState === 'closed') {
      this.pendingInteractiveDismissal_ = false;
      return;
    }
    // The dropdown may have been hidden while the window was being shown.
    if (!this.dropdownIsVisible) {
      this.updateUnboundedWindow_();
    }
  }

  // A click into the bar while it isn't focused selects the whole address,
  // ready to type over, as in Chrome's omnibox; a drag still selects part of
  // it, and a later click places the caret.
  private selectAllOnMouseup_ = false;

  protected onInputMousedown_(e: MouseEvent) {
    this.selectAllOnMouseup_ = e.button === 0 && !this.matches(':focus-within');
  }

  protected onInputMouseup_() {
    const input = this.$.input.inputElement;
    if (this.selectAllOnMouseup_ &&
        input.selectionStart === input.selectionEnd) {
      input.select();
    }
    this.selectAllOnMouseup_ = false;
  }

  protected onInputWrapperKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape' && e.isTrusted) {
      this.escapeKeydownReceived_ = true;
    }
    if (this.handleCommandKey_(e) || this.switchToTabOnEnter_(e)) {
      return;
    }
    const input = this.$.input.inputElement;
    const before = input.value;
    const handled = this.onInputWrapperKeydown(e);
    // The searchbox (built for the New Tab Page's box) empties itself on an
    // Escape with nothing left to undo. The URL bar goes back to the page's
    // address instead, as Chrome's omnibox does.
    if (e.key === 'Escape' && before && !input.value) {
      this.fire('url-reverted');
    }
    // Tab that didn't enter keyword mode moves through the results, as in
    // Chrome's omnibox, instead of taking focus out of the bar.
    if (e.key === 'Tab' && !e.defaultPrevented && !e.altKey && !e.ctrlKey &&
        !e.metaKey && this.dropdownIsVisible) {
      e.preventDefault();
      this.onInputWrapperKeydown_(new KeyboardEvent('keydown', {
        key: e.shiftKey ? 'ArrowUp' : 'ArrowDown',
        cancelable: true,
      }));
    }
    return handled;
  }

  // Keyword mode's chip: the engine's name ("Search Microsoft Bing") in the
  // floating bar; in the sidebar's narrow pill, its keyword ("bing.com"), so
  // the query keeps room.
  protected chipKeywordModel_(): InputKeywordModel|null {
    const model = this.inputKeywordModel;
    if (!model || this.parentElement?.hasAttribute('popover')) {
      return model;
    }
    return {...model, displayText: model.keyword};
  }

  // Commands ----------------------------------------------------------------

  // In commands mode the bar is Koan's: a result still on its way (from the
  // text before ">") must not rewrite the input or the selection.
  //
  // At most one result is drawn per frame: a key brings two or three results
  // (the synchronous pass, then history and suggestions), and drawing each
  // cost a frame's worth of work (#740). The first result after a quiet frame
  // is drawn at once, so typing shows its result without waiting; one that
  // comes in the same frame waits, and a newer one replaces it. It is drawn
  // in a task of its own after the frame, not inside the frame's
  // requestAnimationFrame, so the frame's own work and the drawing don't add
  // up to one long task. Results the input has moved past are dropped when
  // drawn, as upstream does.
  override async onAutocompleteResultChanged(result: AutocompleteResult) {
    if (this.drewResultThisFrame_) {
      this.pendingResult_ = result;
      return;
    }
    this.pendingResult_ = null;
    return this.drawResult_(result);
  }

  private drawResult_(result: AutocompleteResult) {
    if (this.commandsMode_) {
      return;
    }
    this.drewResultThisFrame_ = true;
    requestAnimationFrame(() => {
      this.drewResultThisFrame_ = false;
      if (this.pendingResult_) {
        setTimeout(() => {
          const pending = this.pendingResult_;
          if (pending && !this.drewResultThisFrame_) {
            this.pendingResult_ = null;
            this.drawResult_(pending);
          }
        });
      }
    });
    return super.onAutocompleteResultChanged(result);
  }

  private updateCommands_(input: string) {
    const wasCommandsMode = this.commandsMode_;
    this.commandsMode_ = isCommandsMode(input);
    this.commandsInput_ = input;
    const matches =
        matchCommands(input, this.commandStates_, this.commandRanking_);
    this.commands_ = matches.rows;
    this.commandsAbove_ = matches.above;
    // In commands mode the first command is what Enter runs (none for a
    // loose query led by one that isn't harmless), and a learned harmless
    // command whose whole label is typed; others wait for the arrows.
    this.commandIndex_ = matches.enterIndex;
    this.commandsActive_ = this.commandIndex_ >= 0;
    // Commands mode draws no results, so no result opens the dropdown: the
    // commands are the dropdown. Without this, a ">" typed into an empty
    // sidebar pill drew its list with the pill's see-through fill, over the
    // tab list, and outside the unbounded window (#842). Leaving commands
    // mode for an empty bar (Esc) closes it again; typed text gets results.
    if (this.commandsMode_) {
      this.dropdownIsVisible = this.commands_.length > 0;
    } else if (wasCommandsMode && !input.trim()) {
      this.dropdownIsVisible = false;
    }
  }

  // One engagement with the bar ended: a command run (`used`, its row) or a
  // result opened (-1). The core learns from it (passedOverCommands).
  private recordCommandUse_(used: number) {
    const passedOver =
        passedOverCommands(this.commandsInput_, this.commands_, used);
    const usedId = this.commands_[used]?.command.id ?? '';
    if (usedId || passedOver.length) {
      // eslint-disable-next-line no-restricted-properties
      chrome.send('koanRecordCommandUse', [usedId, passedOver]);
    }
  }

  // Opening a result passes over the commands shown with it.
  override navigateToMatch(matchIndex: number, e: KeyboardEvent|MouseEvent) {
    this.recordCommandUse_(-1);
    super.navigateToMatch(matchIndex, e);
  }

  // A clicked row opens itself (koan-searchbox-match), then says so.
  override onMatchClick() {
    this.recordCommandUse_(-1);
    super.onMatchClick();
  }

  private selectCommand_(index: number) {
    this.commandIndex_ = index;
    this.commandsActive_ = index >= 0;
    if (index >= 0) {
      this.shadowRoot.querySelector(`.commands [data-index="${index}"]`)
          ?.scrollIntoView({block: 'nearest'});
    }
  }

  private refreshCommandStates_() {
    sendWithPromise<Record<string, boolean>>('koanCommandStates')
        .then((states: Record<string, boolean>) => {
          this.commandStates_ = states;
        })
        .catch(() => {});
  }

  protected runCommand_(scored: ScoredCommand) {
    this.recordCommandUse_(this.commands_.indexOf(scored));
    this.fire('koan-run-command', {id: scored.command.id});
  }

  protected onCommandClick_(e: MouseEvent) {
    const row = (e.currentTarget as HTMLElement);
    const scored = this.commands_[Number(row.dataset['index'])];
    if (scored) {
      e.preventDefault();
      this.runCommand_(scored);
    }
  }

  protected onCommandMousedown_(e: MouseEvent) {
    // Keeps focus in the input, so the bar doesn't close before the click.
    e.preventDefault();
  }

  protected commandShortcut_(scored: ScoredCommand): string {
    return scored.command.shortcut?.[this.isMac_ ? 0 : 1] ?? '';
  }

  // Tab on an empty bar enters commands mode; in it, and on a command row,
  // the arrows and Enter belong to the commands. Down from Chrome's last
  // result reaches the commands under it, up from the first command goes
  // back.
  private handleCommandKey_(e: KeyboardEvent): boolean {
    // Keys inside an IME composition are the IME's: Enter confirms the
    // composition and must not run a command.
    if (e.altKey || e.ctrlKey || e.metaKey || e.isComposing) {
      return false;
    }
    const input = this.$.input.inputElement;
    if (e.key === 'Tab' && !e.shiftKey && input.value === '') {
      e.preventDefault();
      this.$.input.setInputText('>');
      input.setSelectionRange(1, 1);
      this.updateCommands_('>');
      return true;
    }
    if (!this.commands_.length) {
      return false;
    }
    const last = this.commands_.length - 1;
    if (this.commandsMode_) {
      switch (e.key) {
        case 'Escape':
          this.$.input.setInputText('');
          this.updateCommands_('');
          break;
        case 'ArrowDown':
          this.selectCommand_(this.commandIndex_ >= last ? 0 :
                                                           this.commandIndex_ + 1);
          break;
        case 'ArrowUp':
          this.selectCommand_(this.commandIndex_ <= 0 ? last :
                                                        this.commandIndex_ - 1);
          break;
        case 'Enter':
          // Nothing selected (a command that isn't harmless leads a loose
          // query, matchCommands): Enter does nothing.
          if (this.commandIndex_ >= 0) {
            this.runCommand_(this.commands_[this.commandIndex_]!);
          }
          break;
        default:
          return false;
      }
      e.preventDefault();
      return true;
    }
    // Learned commands sit above the results (rows 0..above-1), the others
    // under them: the arrows go through them in the order they show.
    const above = this.commandsAbove_;
    if (this.commandIndex_ >= 0) {
      switch (e.key) {
        case 'ArrowDown':
          this.selectCommand_(
              this.commandIndex_ === above - 1 ?
                  (this.hasMatches() ? -1 : Math.min(last, above)) :
                  Math.min(last, this.commandIndex_ + 1));
          break;
        case 'ArrowUp':
          this.selectCommand_(
              this.commandIndex_ === above ? -1 :
                                             Math.max(0, this.commandIndex_ - 1));
          break;
        case 'Enter':
          this.runCommand_(this.commands_[this.commandIndex_]!);
          break;
        default:
          return false;
      }
      e.preventDefault();
      return true;
    }
    const lastResult = (this.result?.matches.length ?? 0) - 1;
    if (e.key === 'ArrowDown' && !e.shiftKey && this.dropdownIsVisible &&
        this.selectedMatchIndex >= lastResult && above <= last) {
      e.preventDefault();
      this.selectCommand_(above);
      return true;
    }
    if (e.key === 'ArrowUp' && !e.shiftKey && above > 0 &&
        this.selectedMatchIndex <= 0) {
      e.preventDefault();
      this.selectCommand_(above - 1);
      return true;
    }
    return false;
  }

  // Koan: Enter on a row whose tab is already open switches to that tab
  // (Arc, Zen), instead of opening its page again; Chrome only switches from
  // the row's "Switch to this tab" button. Modifier keys keep Chrome's
  // meaning (open in a new tab, a window).
  private switchToTabOnEnter_(e: KeyboardEvent): boolean {
    if (e.key !== 'Enter' || e.altKey || e.ctrlKey || e.metaKey ||
        e.shiftKey || e.isComposing || this.selection.state !== SelectionLineState.kNormal ||
        !this.selectedMatch) {
      return false;
    }
    const actionIndex = this.selectedMatch.actions.findIndex(
        action => action.iconPath.endsWith('icons/tab_cr23.svg'));
    if (actionIndex === -1) {
      return false;
    }
    e.preventDefault();
    this.recordCommandUse_(-1);
    // The shell switches itself (it has the tabs; the New Tab Page handler
    // behind this box can't); the browser's own action is the fallback.
    const destination = this.selectedMatch.destinationUrl as unknown;
    const url = typeof destination === 'string' ?
        destination :
        (destination as {url?: string})?.url ?? '';
    const detail = {url, handled: false};
    this.fire('koan-switch-to-tab', detail);
    if (!detail.handled) {
      this.pageHandler().executeAction(
          this.selection.line, actionIndex, this.selectedMatch.destinationUrl,
          mojoTimeTicks(Date.now()), 0, false, false, false, false);
    }
    this.resetMatches();
    return true;
  }

  protected onInputWrapperKeyup_(e: KeyboardEvent) {
    if (e.key !== 'Escape') {
      return;
    }
    const keydownReceived = this.escapeKeydownReceived_;
    this.escapeKeydownReceived_ = false;
    if (!this.pendingInteractiveDismissal_) {
      return;
    }
    this.pendingInteractiveDismissal_ = false;
    if (keydownReceived || !this.isUnboundedWindowShown_()) {
      return;
    }
    // Replay the Escape keydown consumed by the unbounded window.
    this.$.input.inputElement.dispatchEvent(new KeyboardEvent('keydown', {
      key: 'Escape',
      code: 'Escape',
      bubbles: true,
      cancelable: true,
      composed: true,
      shiftKey: e.shiftKey,
      ctrlKey: e.ctrlKey,
      altKey: e.altKey,
      metaKey: e.metaKey,
    }));
  }

  protected onInputWrapperFocusout_(e: FocusEvent) {
    this.pendingInteractiveDismissal_ = false;
    this.escapeKeydownReceived_ = false;
    // The window lost focus, and focus stays in the bar to come back with it:
    // that is not leaving the bar. Upstream's handler doesn't tell the two
    // apart; it would empty a bar queried empty and hide the dropdown, and
    // leave a ">" list behind with nothing typed and Enter still running it
    // (#842).
    if (this.keepsFocusOnWindowBlur(e)) {
      return;
    }
    this.onInputWrapperFocusout(e);
  }

  // A focusout from the window losing focus while focus stays in the bar
  // (Blink keeps the focused element then). A move elsewhere has cleared it
  // by the time focusout fires.
  keepsFocusOnWindowBlur(e: FocusEvent): boolean {
    return !e.relatedTarget && !document.hasFocus() &&
        this.$.inputWrapper.contains(this.shadowRoot.activeElement);
  }

  // Focus left the bar while the window was unfocused, where Blink fires no
  // focusout (a tab switch moved it to the page): what a focusout does.
  focusLeft() {
    this.onInputWrapperFocusout(new FocusEvent('focusout'));
  }

  focusInput() {
    this.$.input.focus();
  }

  setInputText(text: string) {
    this.$.input.setInputText(text);
    this.updateCommands_('');
  }

  // Drops any cached autocomplete result, selection, pending throttled update,
  // and keyword mode so a newly opened or dismissed bar cannot carry a
  // previous match's favicon or state forward.
  resetMatches() {
    this.pendingResult_ = null;
    this.keywordModeManager.exit();
    this.clearAutocompleteMatches();
  }

  selectAll() {
    this.$.input.select();
  }

  //========================================================================
  // SearchboxMixin abstract method implementations
  //========================================================================

  override getInputElement(): SearchboxInputElement {
    return this.$.input;
  }

  override getDropdownElement(): SearchboxDropdownElement {
    return this.$.matches;
  }

  override getWrapperElement(): HTMLElement {
    return this.$.inputWrapper;
  }

  // Koan: the URL bar was opened for a new tab (Ctrl+T, "+ New Tab"): what is
  // picked opens in a new foreground tab, as Ctrl+Shift+Enter would.
  newTabMode: boolean = false;

  override pageHandler(): PageHandlerInterface {
    if (!this.newTabMode) {
      return this.pageHandler_;
    }
    const handler = this.pageHandler_;
    return new Proxy(handler, {
      get(target, property, receiver) {
        if (property !== 'openAutocompleteMatch') {
          const value = Reflect.get(target, property, receiver);
          return typeof value === 'function' ? value.bind(target) : value;
        }
        return (...args: unknown[]) => {
          // (sequence, line, url, matchesShowing, mouseButton, modifiers, kbd)
          const modifiers = args[5] as {[key: string]: boolean};
          args[5] = {
            ...modifiers,
            altKey: false,
            ctrlKey: !isMac(),
            metaKey: isMac(),
            shiftKey: true,
          };
          return (target.openAutocompleteMatch as Function).apply(target, args);
        };
      },
    });
  }

  protected shouldShowVoiceLens_(isEnabled: boolean): boolean {
    if (!isEnabled) {
      return false;
    }

    if (!this.isInputEmpty()) {
      return false;
    }

    return true;
  }

  //========================================================================
  // Event handlers
  //========================================================================

  protected onInputFocusin_() {
    this.pageHandler_.onFocusChanged(true);
    this.refreshCommandStates_();
    // Focus back in the bar (the window came back): the commands follow the
    // text, whatever changed it meanwhile; a selection made with the arrows
    // stays when nothing did.
    const value = this.$.input.inputElement.value;
    if (value !== this.commandsInput_ ||
        isCommandsMode(value) !== this.commandsMode_) {
      this.updateCommands_(value);
    } else if (this.commandsMode_) {
      this.dropdownIsVisible = this.commands_.length > 0;
    }
  }

  // Focus coming back to the bar queries autocomplete for its text, unless
  // the dropdown shows; a ">" command is not a query.
  override onInputFocusChanged(e: CustomEvent<{value: string}>) {
    if (!isCommandsMode(e.detail.value)) {
      super.onInputFocusChanged(e);
    }
  }

  protected computePlaceholderText_(): string {
    if (this.placeholderText) {
      return this.placeholderText;
    }
    // Koan: names the default engine, as the Views omnibox does (upstream's
    // says Google whatever the engine); nothing without one.
    return this.searchEngineName_ ?
        this.i18n('koanSearchBoxHint', this.searchEngineName_) :
        '';
  }

  protected onSearchboxInputTextUpdated_(
      e: CustomEvent<{value: string, isComposing: boolean}>) {
    // Commands mode never reaches autocomplete: what is typed after ">" is
    // for Koan, not for the search engine's suggestions.
    if (!isCommandsMode(e.detail.value)) {
      this.onSearchboxInputTextUpdated(e);
    }
    this.updateCommands_(e.detail.value);
  }

  protected onVoiceSearchClick_() {
    this.dispatchEvent(new Event('open-voice-search'));
  }

  protected onLensSearchClick_() {
    this.dropdownIsVisible = false;
    this.dispatchEvent(new Event('open-lens-search'));
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'webui-browser-searchbox': WebuiBrowserSearchboxElement;
  }
}

customElements.define(
    WebuiBrowserSearchboxElement.is, WebuiBrowserSearchboxElement);
