#!/usr/bin/env python3
"""pages.txt and symbols.txt to ../ng_text.c and ../ng_text.h, as they take a third less room packed.
   python3 aprs_ng/text/pack.py            after a change in one of them
   python3 aprs_ng/text/pack.py --check    only says whether the two are up to date
pages.txt: each page after a line === NAME, at most 9 lines of 20 characters. symbols.txt: a line each, its table, its code and its name.
A byte from 0x80 on stands for a pair of bytes, each a character or another pair."""
import collections, os, sys
here = os.path.dirname(os.path.abspath(__file__))
app = os.path.dirname(here)
names, pages = [], []
for line in open(f'{here}/pages.txt', encoding='ascii').read().splitlines():
    if line.startswith('=== '):
        names.append(line[4:])
        pages.append([])
    else:
        pages[-1].append(line)
for n, p in zip(names, pages):
    if not 1 <= len(p) <= 9 or any(len(x) > 20 or x != x.rstrip() for x in p):
        sys.exit(f'WRONG: {n} is not 1 to 9 lines of 20 characters')
symbols = open(f'{here}/symbols.txt', encoding='ascii').read()
plain = ['\f'.join('\n'.join(p) for p in pages) + '\f', symbols]
packed, pairs = [[ord(c) for c in t] for t in plain], []
while len(pairs) < 128:
    seen = collections.Counter()
    for t in packed:
        k = 0
        while k < len(t) - 1:
            seen[t[k], t[k + 1]] += 1
            k += 2 if t[k] == t[k + 1] == (t[k + 2] if k + 2 < len(t) else -1) else 1
    pair, times = min(seen.items(), key=lambda x: (-x[1], x[0]))
    if times < 4:
        break
    for a, t in enumerate(packed):
        out, k = [], 0
        while k < len(t):
            if tuple(t[k:k + 2]) == pair:
                out.append(0x80 + len(pairs))
                k += 2
            else:
                out.append(t[k])
                k += 1
        packed[a] = out
    pairs.append(pair)
def deep(c):
    return 0 if c < 0x80 else 1 + max(map(deep, pairs[c - 0x80]))
depth = max(map(deep, range(0x80 + len(pairs))))
if depth > 12:
    sys.exit('WRONG: NG_DEPTH in ng_text.h is too small')
def rows(v):
    return ''.join('\t' + ' '.join(f'{x},' for x in v[i:i + 24]) + '\n' for i in range(0, len(v), 24))
c = f"""/* Made by text/pack.py from text/pages.txt and text/symbols.txt: change those. */
#include "ng_text.h"

static const uint8_t PAIRS[] = {{
{rows([x for p in pairs for x in p])}}};
const uint8_t NG_PAGES[] = {{
{rows(packed[0] + [0])}}};
const uint8_t NG_SYMBOLS[] = {{
{rows(packed[1] + [0])}}};

char nt_next(NgText *t)
{{
	unsigned c = t->n ? t->wait[--t->n] : *t->at ? *t->at++ : 0;

	while (c & 0x80u) {{
		t->wait[t->n++] = PAIRS[2u * (c - 0x80u) + 1u];
		c = PAIRS[2u * (c - 0x80u)];
	}}
	return (char)c;
}}

char nt_line(NgText *t, char *line)
{{
	char c;

	while ((c = nt_next(t)) >= ' ')
		*line++ = c;
	*line = 0;
	return c;
}}
"""
h = """/* The fixed texts, packed. Made by text/pack.py: change text/pages.txt and text/symbols.txt, or this in the script. */
#ifndef NG_TEXT_H
#define NG_TEXT_H

#include <stdint.h>

/* the pages, in the order of pages.txt */
enum {
""" + ''.join(f'\t{n},\n' for n in names) + """};
#define NG_DEPTH 12u

typedef struct {
	const uint8_t *at;
	uint8_t n, wait[NG_DEPTH];
} NgText;                                    /* { NG_PAGES } or { NG_SYMBOLS } starts at the first character */

extern const uint8_t NG_PAGES[], NG_SYMBOLS[];
char nt_next(NgText *t);                     /* 0: the end */
char nt_line(NgText *t, char *line);         /* up to what is returned: \\n, \\f at the end of a page, or 0 */

#endif
"""
stale = [n for n, want in (('ng_text.c', c), ('ng_text.h', h)) if not os.path.exists(f'{app}/{n}') or open(f'{app}/{n}', encoding='ascii').read() != want]
if '--check' in sys.argv:
    sys.exit(f'WRONG: {", ".join(stale)}: run text/pack.py' if stale else None)
for n, want in (('ng_text.c', c), ('ng_text.h', h)):
    open(f'{app}/{n}', 'w', encoding='ascii').write(want)
print(f'{sum(map(len, plain))} characters in {sum(map(len, packed)) + 2} bytes and {len(pairs)} pairs, {depth} deep')
