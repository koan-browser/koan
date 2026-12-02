#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Koan's panes in chrome://settings agree across the C++, the JS and the
hook patches.

Koan's settings are a SettingsPlugin of Chromium's settings app
(koan_settings_ui.h). The panes are listed in C++ (kPanes), but Chromium's
routes, menu items and the script tag are static markup in patches, and the
plugin is plain JS served by the browser. A pane or file renamed on one side
only gives a menu item that opens nothing, a blank icon (Agent Control,
2026-11-11) or a page without Koan's panes, and no compile error. This parses
the files, so it runs in CI without a build.
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
WEBUI = ROOT / 'src/browser/ui/webui'
SETTINGS = ROOT / 'patches/chrome/browser/resources/settings'


def added_lines(patch):
  return '\n'.join(
      line[1:] for line in (SETTINGS / patch).read_text().splitlines()
      if line.startswith('+') and not line.startswith('+++'))


def pane_ids():
  rows = (WEBUI / 'koan_settings_rows.cc').read_text()
  header = (WEBUI / 'koan_settings_rows.h').read_text()
  table = re.search(r'kPanes\[\]\s*=\s*\{(.*?)\n\};', rows, re.S)
  assert table, 'kPanes not found'
  constants = dict(
      re.findall(r'constexpr char (k\w+)\[\]\s*=\s*"([^"]+)"', header))
  ids = []
  for entry in re.findall(r'\{\s*("[^"]+"|k\w+)\s*,', table.group(1)):
    ids.append(entry.strip('"') if entry.startswith('"') else constants[entry])
  return ids


JS = (WEBUI / 'resources/koan_settings_page.js').read_text()


class SettingsShellTest(unittest.TestCase):

  def test_routes_match_the_panes(self):
    route = added_lines('route.ts.patch')
    listed = re.search(r'for \(const pane of \[([^\]]*)\]\)', route)
    self.assertTrue(listed, 'route.ts patch: no Koan pane list')
    self.assertEqual(
        [p.strip().strip("'").lower() for p in listed.group(1).split(',')],
        pane_ids())

  def test_menu_lists_every_pane_with_its_title_and_icon(self):
    menu = added_lines('settings_menu/settings_menu.html.patch')
    icons = re.search(r'const ICONS = \{(.*?)\n\};', JS, re.S)
    self.assertTrue(icons, 'koan_settings_page.js: no ICONS')
    icon_ids = re.findall(r'^\s*(\w+):', icons.group(1), re.M)
    hrefs = re.findall(r'href="/koan/(\w+)"', menu)
    self.assertEqual(hrefs, pane_ids())
    for pane in pane_ids():
      with self.subTest(pane=pane):
        title = 'koanPane' + pane[0].upper() + pane[1:]
        self.assertIn('$i18n{%s}' % title, menu)
        self.assertIn('icon="koan:%s"' % pane, menu)
        self.assertIn(pane, icon_ids)

  def test_first_pane_is_where_settings_opens(self):
    constants = (ROOT / 'src/common/koan_url_constants.h').read_text()
    self.assertIn('kSettingsURL[] = "chrome://settings/koan/%s"' %
                  pane_ids()[0], constants)
    self.assertIn("getRouteForPath('/koan/%s')" % pane_ids()[0],
                  added_lines('route.ts.patch'))

  def test_page_loads_the_served_files(self):
    ui = (WEBUI / 'koan_settings_ui.cc').read_text()
    served = set(re.findall(r'\{"(koan_[\w.]+)", File::', ui))
    used = {'koan_settings_page.js'}
    used |= set(re.findall(r"href: '(koan_[\w.]+)'", JS))
    used |= set(re.findall(r"href: `(koan_[\w.]+)", JS))
    used |= set(re.findall(r'url\(/(koan_[\w.]+)\)', ui))
    self.assertEqual(used, served)
    # fetch() refuses chrome:// URLs (Mac cycle 14: koan_chromium.css never
    # loaded), so the page loads its files as <link>s.
    self.assertNotRegex(JS, r'fetch\([`\'"]')
    self.assertIn('<koan-settings-page>',
                  added_lines('settings_main/settings_main.html.patch'))
    self.assertIn("customElements.define('koan-settings-page'", JS)

  def test_settings_build_loads_the_plugin(self):
    # settings_main.ts imports the plugin, which the browser serves outside the
    # bundle: Chromium's lint wants the import (web-component-missing-deps
    # looks for koan_settings_page.js), tsc a declaration of the module
    # (noUncheckedSideEffectImports) and rollup an exclude.
    url = 'chrome://settings/koan_settings_page.js'
    self.assertIn("import '%s';" % url,
                  added_lines('settings_main/settings_main.ts.patch'))
    build = added_lines('BUILD.gn.patch')
    self.assertIn('"%s"' % url, build)
    definitions = re.search(r'"//koan/(\S+\.d\.ts)"', build)
    self.assertTrue(definitions, 'BUILD.gn patch: no Koan ts_definitions')
    declared = (ROOT / 'src' / definitions.group(1)).read_text()
    self.assertIn("declare module '%s'" % url, declared)

  def test_plugin_imports_only_shared_resources(self):
    # The settings bundle has its own copy of every chrome://resources module
    # but these (BUNDLE_JS_EXCLUDES in bundle_js_excludes.gni); importing
    # another one loads a second copy, which defines its elements again and
    # stops the settings app (cr-iconset, 2026-11-12).
    shared = {'chrome://resources/js/cr.js',
              'chrome://resources/js/load_time_data.js',
              'chrome://resources/lit/v3_0/lit.rollup.js'}
    imports = set(re.findall(r"^import (?:[^'\n]* from )?'([^']+)';", JS, re.M))
    self.assertTrue(imports)
    self.assertLessEqual(imports, shared)
    self.assertNotIn("customElements.define('cr-", JS)

  def test_messages_are_koan_prefixed_and_handled(self):
    handlers = ''.join(
        (WEBUI / f).read_text()
        for f in ('koan_settings_handler.cc',
                  'koan_agent_containers_handler.cc',
                  'koan_agent_setup_handler.cc',
                  'koan_profiles_handler.cc',
                  'koan_switch_handler.cc'))
    registered = set(re.findall(r'RegisterMessageCallback\(\s*"(\w+)"', handlers))
    sent = set(re.findall(r"(?:sendWithPromise|chrome\.send)\('(\w+)'", JS))
    self.assertTrue(sent)
    self.assertLessEqual(sent, registered)
    fired = set(re.findall(r'FireWebUIListener\(\s*"([\w-]+)"', handlers))
    listened = set(re.findall(r"addWebUiListener\('([\w-]+)'", JS))
    self.assertEqual(listened, fired)
    # The page shares one WebUI with Chromium's settings handlers, and a
    # second handler for a name is ignored.
    for name in registered:
      self.assertTrue(name.startswith('koan'), name)
    for name in fired:
      self.assertTrue(name.startswith('koan-'), name)

  def test_script_has_no_i18n_placeholders(self):
    # chrome://settings replaces $i18n{...} in the JS it serves.
    self.assertNotIn('$i18n', JS)



CHROMIUM_CSS = ROOT / 'src/browser/ui/webui/resources/koan_chromium.css'
CR_ELEMENTS = 'ui/webui/resources/cr_elements'


def chromium_file(path):
  """Pristine upstream `path`, or None without a Chromium checkout (CI)."""
  import os
  for src in (os.environ.get('KOAN_CHROMIUM_SRC'), ROOT / 'chromium/src'):
    if src and (pathlib.Path(src) / path).is_file():
      return (pathlib.Path(src) / path).read_text()
  return None


def css_rules(css):
  """{selector: body} of a flat stylesheet (one level of @media unwrapped),
  each selector of a list on its own."""
  css = re.sub(r'/\*.*?\*/', '', css, flags=re.S)
  css = re.sub(r'@media[^{]*\{((?:[^{}]*\{[^{}]*\})*)\s*\}', r'\1', css)
  rules = {}
  for selectors, body in re.findall(r'([^{}]+)\{([^{}]*)\}', css):
    for selector in selectors.split(','):
      key = ' '.join(selector.split())
      rules[key] = rules.get(key, '') + body
  return rules


class SwitchAndRadioStyleTest(unittest.TestCase):
  """#419: koan_chromium.css sizes cr-toggle through cr_toggle.css's own
  variables. A fixed #bar width over upstream's 26 px --cr-toggle-bar-width
  left the "on" knob short of the right edge, since upstream derives the
  knob's centre and travel from the variable."""

  # cr_toggle.css's :host states that redefine the knob's size (158).
  TOGGLE_STATES = ('', ':active', '[checked]', '[checked]:active')

  def setUp(self):
    self.rules = css_rules(CHROMIUM_CSS.read_text())

  def test_toggle_is_sized_by_upstream_variables_in_every_state(self):
    for state in self.TOGGLE_STATES:
      body = self.rules.get(':host(cr-toggle%s)' % state, '')
      self.assertRegex(body, r'--cr-toggle-bar-width:\s*32px', state)
      self.assertRegex(body, r'--cr-toggle-knob-diameter:\s*16px', state)

  def test_toggle_has_no_fixed_widths(self):
    for selector, body in self.rules.items():
      if selector.startswith(':host(cr-toggle'):
        self.assertNotRegex(body, r'(^|;)\s*(min-|max-)?width\s*:',
                            selector)

  def test_toggle_eases_in_150ms_and_has_focus_and_disabled_states(self):
    self.assertRegex(self.rules[':host(cr-toggle) #knob'],
                     r'transition:\s*transform 150ms')
    self.assertIn('box-shadow',
                  self.rules[':host(cr-toggle:focus-visible) #bar'])
    self.assertIn('opacity: 0.5', self.rules[':host(cr-toggle[disabled])'])

  def test_unchecked_radio_ring_is_not_bare_input(self):
    for host in ('cr-radio-button', 'controlled-radio-button',
                 'settings-collapse-radio-button'):
      body = self.rules.get(':host(%s)' % host, '')
      self.assertIn('--cr-radio-button-unchecked-color', body, host)
      self.assertIn('--cr-radio-button-checked-color: var(--primary)', body,
                    host)
    ring = re.search(r'--koan-radio-ring:\s*([^;]+);',
                     self.rules[':host(cr-radio-button)']).group(1)
    self.assertIn('var(--foreground)', ring)

  def test_upstream_still_uses_these_variables(self):
    toggle = chromium_file(CR_ELEMENTS + '/cr_toggle/cr_toggle.css')
    radio = chromium_file(
        CR_ELEMENTS + '/cr_radio_button/cr_radio_button_style_lit.css')
    if toggle is None or radio is None:
      self.skipTest('no Chromium checkout')
    upstream = css_rules(toggle)
    # The knob's travel and centre come from the bar width variable, and the
    # bar is drawn at that width.
    self.assertRegex(upstream['#knob'],
                     r'--cr-toggle-knob-travel-distance_:\s*calc\(\s*0\.5 \* '
                     r'var\(--cr-toggle-bar-width\)')
    self.assertIn('width: var(--cr-toggle-knob-diameter)', upstream['#knob'])
    self.assertIn('width: var(--cr-toggle-bar-width)', upstream['#bar'])
    self.assertIn('var(--cr-toggle-knob-position-end_)',
                  upstream[':host([checked]) #knob'])
    # Every upstream state that resizes the knob has a Koan rule.
    resized = {s[len(':host'):].strip('()') for s, b in upstream.items()
               if s.startswith(':host') and ' ' not in s and
               '--cr-toggle-knob-diameter' in b}
    self.assertLessEqual(resized, set(self.TOGGLE_STATES))
    self.assertIn('var(--cr-radio-button-unchecked-color)',
                  css_rules(radio)['.disc-border'])

if __name__ == '__main__':
  unittest.main()
