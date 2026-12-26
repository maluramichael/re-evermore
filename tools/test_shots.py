"""uv run --no-project python -I tools/test_shots.py"""
import importlib.util
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location("shots", Path(__file__).with_name("shots.py"))
shots = importlib.util.module_from_spec(spec)
spec.loader.exec_module(shots)


class Shots(unittest.TestCase):
    LIST = '# comment\n\nmenu | Main "menu" & more |\nfight | A fight | -level "a b" -at 4\nend | The end | -x\n'

    def test_list(self):
        got = shots.read_list(self.LIST)
        self.assertEqual([s[0] for s in got], ["menu", "fight", "end"])
        self.assertEqual(got[0][2], [])
        self.assertEqual(got[1][2], ["-level", "a b", "-at", "4"])
        self.assertRaises(SystemExit, shots.read_list, "../x | bad | ")

    def test_gallery_has_no_header_row_and_escapes(self):
        text = shots.gallery(shots.read_list(self.LIST))
        self.assertEqual((text.count("<tr>"), text.count("<td ")), (2, 3))
        self.assertIn("Main &quot;menu&quot; &amp; more", text)
        self.assertNotIn("|", text)

    def test_block_is_replaced_and_stays(self):
        got = shots.read_list(self.LIST)
        old = "# T\n\n<!-- gallery:start -->\nold \\1\n<!-- gallery:end -->\n\n## End\n"
        new = shots.with_gallery(old, got)
        self.assertNotIn("old", new)
        self.assertTrue(new.startswith("# T\n") and new.endswith("## End\n"))
        self.assertEqual(shots.with_gallery(new, got), new)
        self.assertIn("## Screenshots", shots.with_gallery("# T\n", got))

    def test_switches_of_the_script(self):
        args = ["-keys", "@k.txt", "-gif", "1", "9", "2", "-pick", "06-flug"]
        self.assertEqual(shots.picture("bolts", args), "bolts.gif")
        args, gif = shots.cut(args, "-gif", 3)
        args, pick = shots.cut(args, "-pick", 1)
        self.assertEqual((args, gif, pick), (["-keys", "@k.txt"], ["1", "9", "2"], ["06-flug"]))
        self.assertEqual(shots.cut(args, "-gif", 3), (args, []))


if __name__ == "__main__":
    unittest.main()
