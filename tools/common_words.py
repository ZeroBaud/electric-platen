#!/usr/bin/env python3
"""Makes words/american-common.txt: the words of words/american.txt that are common.

    tools/common_words.py scowl.txt words/american.txt > words/american-common.txt

scowl.txt is the English Speller Database (words/README.md says where it is). A line there starts with how common its words are,
35 being the most common group: "35 [ukfreq] 50: aardvark <n>: aardvarks, aardvark's". Only needed again for a newer list."""
import re
import sys


def main():
    known = set(open(sys.argv[2], encoding='ascii').read().split())
    common = set()
    for line in open(sys.argv[1], encoding='utf-8'):
        if not re.match(r'35\b', line):
            continue
        # What stands before the first colon is the level; codes for other spellings may follow, and marks in < > or after a #.
        text = re.sub(r'<[^>]*>|\{[^}]*\}|\([^)]*\)|#.*', ' ', line.split(':', 1)[1])
        text = re.sub(r'^(?:\s*[A-Z_][A-Za-z_. ]{0,20}:)', ' ', text) if re.match(r'\s*[ABCDZ_][A-Za-z.\- ]*:', text) else text
        common.update(word.strip("-+@~!†*?.") for part in re.split(r'[:,|]', text) for word in part.split())
    sys.stdout.write(''.join(word + '\n' for word in sorted(common & known)))


main()
