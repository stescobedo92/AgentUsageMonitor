"""Offline checks for agent artwork shared by the two WinUI views."""

from pathlib import Path
import unittest
import xml.etree.ElementTree as ET


WINDOWS = Path(__file__).resolve().parents[1] / "AgentUsageMonitor/ui/windows"
XAML = "{http://schemas.microsoft.com/winfx/2006/xaml}"
AGENTS = {"Codex", "Claude Code", "OpenCode", "Gemini CLI", "GitHub Copilot CLI"}


class AgentIcons(unittest.TestCase):
    def test_each_supported_mark_has_distinct_embedded_geometry(self):
        templates = ET.parse(WINDOWS / "agent-icons.xaml").getroot()
        self.assertCountEqual([item.attrib[XAML + "Key"] for item in templates], AGENTS)
        shapes = set()
        for item in templates:
            paths = tuple(p.attrib["Data"] for p in item.iterfind(".//{*}Path"))
            self.assertTrue(paths)
            shapes.add(paths)
        self.assertEqual(len(shapes), len(AGENTS))
        self.assertIsNone(templates.find(".//{*}Image"))

    def test_both_views_use_decorative_icons_and_text_labels(self):
        for view in ("expander.xaml", "section.xaml"):
            with self.subTest(view=view):
                root = ET.parse(WINDOWS / view).getroot()
                icon = root.find(f".//{{*}}Viewbox[@{XAML}Name='AgentIcon']")
                self.assertIsNotNone(icon)
                self.assertEqual(icon.attrib["AutomationProperties.AccessibilityView"], "Raw")
                self.assertEqual(icon.attrib["IsHitTestVisible"], "False")
                self.assertIsNotNone(root.find(f".//{{*}}TextBlock[@{XAML}Name='Name']"))
