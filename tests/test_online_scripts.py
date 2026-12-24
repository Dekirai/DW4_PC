"""The scripts of tests/online_scripts: together they use every word the test driver knows.

The ctest online_script loads them (tests/online_script_tests.cpp), so a word that a change of the driver breaks or drops
shows there. This test reads the driver's own lists of actions and conditions (src/game/online_script.cpp) and names every
word that stands in no script: a new word needs a line in one of them.
"""
import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DRIVER = os.path.join(ROOT, 'src', 'game', 'online_script.cpp')
SCRIPTS = os.path.join(ROOT, 'tests', 'online_scripts')
# Actions whose line is text or a fixed choice: no conditions behind them.
TEXT_ACTIONS = ('log', 'chat', 'type', 'shot', 'f1')


def driver_words(source, function):
    """The words of known_action or known_condition: the list, and the conditions with a name or a number behind a ':'."""
    body = source[source.index('bool OnlineScript::%s(' % function):]
    body = body[:body.index('\n}\n')]
    listed, rest = body.split('};', 1)
    words = set(re.findall(r'"([a-z0-9]+)"', listed))
    words.update(re.findall(r'starts_with\("([a-z]+:)"\)', rest))
    words.update(re.findall(r'key == "([a-z]+)"', rest))
    return words


def script_words(text):
    """The actions and the conditions of a script (a condition with a ':' only up to it)."""
    actions, conditions = set(), set()
    for line in text.splitlines():
        words = re.sub(r'(^|(?<=[ \t]))#.*', '', line).split()
        if not words:
            continue
        actions.add(words[0])
        if words[0] in TEXT_ACTIONS:
            continue
        behind = False
        for word in words[1:]:
            if word in ('until', 'fail'):
                behind = True
            elif behind and word != 'or':
                for condition in filter(None, word.split(',')):
                    conditions.add(re.match(r'[a-z]+:?', condition).group())
    return actions, conditions


class OnlineScriptsTest(unittest.TestCase):
    def setUp(self):
        self.texts = {}
        for name in sorted(os.listdir(SCRIPTS)):
            with open(os.path.join(SCRIPTS, name), encoding='utf-8') as f:
                self.texts[name] = f.read()

    def test_every_word_of_the_driver_stands_in_a_script(self):
        with open(DRIVER, encoding='utf-8') as f:
            source = f.read()
        used = [script_words(text) for text in self.texts.values()]
        for index, function in enumerate(('known_action', 'known_condition')):
            words = driver_words(source, function)
            self.assertGreater(len(words), 30, function)
            missing = sorted(words - set().union(*(u[index] for u in used)))
            self.assertEqual(missing, [], '%s: write a line with these words into a script of tests/online_scripts' % function)

    def test_the_scripts_stand_alone(self):
        for name, text in self.texts.items():
            self.assertTrue(name.endswith('.script'), name)
            self.assertTrue(text.startswith('# '), '%s: the first line says what the script does' % name)
            # {user:b} or @90 are the online test runner's: it writes a scenario's real names and times there.
            self.assertNotRegex(text, r'\{|=@', name)


if __name__ == '__main__':
    unittest.main()
