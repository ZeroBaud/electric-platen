# Word 5.5 sample documents (not included)

The Word for DOS tests run against 13 sample documents made by Microsoft
Word 5.5 itself. They are Microsoft's files, so they are not in this
repository. Without them those tests are skipped (the test run says so).

To run them:

1. Download Microsoft's free Word 5.5 for DOS, `Wd55_ben.exe`:
   https://download.microsoft.com/download/word97win/Wd55_be/97/WIN98/EN-US/Wd55_ben.exe
   (sha256 0bcc30dc4e7b48e714178e0e6c87d392c51d5b71079f7a7e319602b26f239113).
   It is a self-extracting zip; unzip it.
2. The documents are the compressed `.DO$` files: CHARTEST, LETTER, MACROCNV,
   MEMO, NEWS, OCTOBER, OS2_NOTE, PRINTERS, REPORT, TYPOS, WINNERS, WORD_DCA,
   WORD_RTF. They use Microsoft's KWAJ compression (method 2, LZSS; window of
   4096 spaces, starting at 4096 - 18). Expand each and name it `NAME.DOC`.
3. Put them in `var/samples/word55/` (or point `EP_SAMPLES` at their
   folder) and check them against SHA256SUMS here.

Word binary files (start 31 BE 00 00 00 AB): CHARTEST, LETTER, MEMO, NEWS,
OCTOBER, REPORT, TYPOS, WINNERS. The other five are plain DOS text despite the
name. Electric Platen never runs Word.
