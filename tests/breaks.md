# Printed line break checks

`make check` runs a small font-width, memory-release and line-start check without
outside files. With the local C++ 0.5.0 library and g++ it also compares Draft line
starts for the Word demos and available samples. `breaks_check FILE` and
`breaks_reference FILE` emit paragraph numbers and offsets (both zero based).
Set EP_SCREEN_BREAKS=1 for the previous screen wrapping in either program.
All settings and scratch files in the check runner use a temporary home.

Measured PDF starts agree except for existing screen-wrap differences in
SHOPBOOK.DOC. The comparison verifies that their differing
starts are exactly the same with printed breaks off. SHOPBOOK has 256 starts
only in C and 294 only in C++. These are additional to the
permitted justified-list difference; they have not been changed by this step.
No difference was found in OCTOBER.DOC. Picture rows are compared once at their
first stored offset, without repeated box decoration rows.

MACROCNV, OS2_NOTE, PRINTERS, WORD_DCA and WORD_RTF have .DOC names but are not
binary Word files; the reference Word parser rejects them. They are excluded
from this Word-layout comparison. The ordinary checks still cover text import.

PDF keeps eight tables of 352 unsigned 16-bit widths (5,632 bytes), covering
Unicode letters in code pages 437 and 850. Tables are separate allocations;
font metadata remains when the tables are freed. Paper and Windows were not
tested. `sheets_check FILE SEED STEPS pdf.epf` compares Layout's sheets after random
edits with freshly made ones while lines break as printed.
