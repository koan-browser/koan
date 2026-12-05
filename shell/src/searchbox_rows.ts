// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Koan: the shape of the URL bar's result rows. The rows are the New Tab
// Page's (cr-searchbox-match, served by the browser): flag-shaped, square on
// the left and a pill on the right, 16px short of the right edge, with a bar
// marking the selection. In the floating card they are plain rounded rows,
// like the sidebar's tabs; the selection shows by its fill alone. The shape is
// in the row's shadow CSS with no variables, so a sheet is adopted into each
// row as it appears, leaving the upstream component unchanged. Colours stay
// in app.css (#addressBox), where they map to the theme.

const rowSheet = new CSSStyleSheet();
rowSheet.replaceSync(`
  :host(:not([is-lens-searchbox_])) .container:not(.actions) {
    margin-inline-end: 0;
    border-radius: var(--koan-radius-row);
  }
  /* The query keeps its room in a narrow row; the description ("- Microsoft
     Bing Search") is cut first. Title-and-URL rows keep upstream's split. */
  #primaryText {
    flex-shrink: 0;
    max-width: 100%;
  }
  /* Upstream shows it with a more specific selector. */
  #focusIndicator {
    display: none !important;
  }
`);

function adopt(row: Element) {
  const root = row.shadowRoot;
  if (root && !root.adoptedStyleSheets.includes(rowSheet)) {
    root.adoptedStyleSheets = [...root.adoptedStyleSheets, rowSheet];
  }
}

// Watches `dropdown` (a cr-searchbox-dropdown) and styles every result row it
// renders. Work happens only when rows are added.
export function styleSearchboxRows(dropdown: HTMLElement) {
  const root = dropdown.shadowRoot;
  if (!root) {
    return;
  }
  root.querySelectorAll('cr-searchbox-match').forEach(adopt);
  new MutationObserver(records => {
    for (const record of records) {
      record.addedNodes.forEach(node => {
        if (node instanceof Element) {
          if (node.localName === 'cr-searchbox-match') {
            adopt(node);
          }
          node.querySelectorAll('cr-searchbox-match').forEach(adopt);
        }
      });
    }
  }).observe(root, {childList: true, subtree: true});
}
