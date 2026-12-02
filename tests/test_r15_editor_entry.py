#!/usr/bin/env python3
"""Check that both menu IDs dispatch to the same linked HEX Editor."""
from pathlib import Path
import re
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
source = (root / 'menu_actions.cpp').read_text()
menu = ET.parse(root / 'config/menu.cfg')
for action in ('raw_binary_editor', 'hex_editor'):
    matches = re.findall(r'if\s*\(action\s*==\s*"' + action + r'"\)\s*show_hex_editor\(([^)]*)\);', source)
    assert matches == [''], (action, matches)
    assert len(menu.findall(f'.//menuitem[@id="{action}"]')) == 1, action
assert 'void show_hex_editor(bool compare = false, bool rawCopy = false);' in (root / 'mainwindow.h').read_text()
assert 'editor->setDocuments(std::move(bridge),initial);' in source
assert 'show_hex_editor(false,true)' not in source
assert menu.find('.//menuitem[@id="raw_binary_editor"]').get('tooltip') == 'Open HEX Editor'
print('PASS: both menu IDs use the same linked HEX Editor, with unchanged document defaults (source and XML wiring)')
