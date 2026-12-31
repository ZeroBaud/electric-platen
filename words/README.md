# Word lists for Spelling

`american.txt` is the American English word list, normal size, of the English Speller Database (ESDB, formerly SCOWL) by Kevin Atkinson, unchanged:
`en_US.txt` of <https://github.com/en-wl/wordlist-diff>, tag `rel-2026.02.25`, SHA-256
`4ff7e0b6d86763e1e042ffd746e94cdf4432618702deac303a1669e2a838db04`. `LICENSE.txt` is its copyright notice, which goes along with every copy.

`tools/make_words.c` packs a list into the file that the program reads. `src/words.h` says what that file looks like.

`american-common.txt` holds those of its words that are common, so that suggestions can begin with them. `tools/common_words.py` made it from `scowl.txt`
(same place and tag, SHA-256 `3da811b80d7163069e9676537845c49161a33505f24ad6bfcead92fe2cf10e41`): all words of its most common group, 35.
