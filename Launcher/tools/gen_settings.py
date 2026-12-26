"""Makes src\\settings_table.inc from the DLL's sources, so that the Settings page has the names, help texts, groups and limits of the
menu in the game. The sources are only read.

  gen_settings.py            writes the table
  gen_settings.py --check    says whether the table still fits the sources (exit code 1 if not)"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.environ.get('DW5_OVERHAUL_SRC') or os.path.join(os.path.dirname(os.path.dirname(HERE)), 'Overhaul', 'src')
OUT = os.path.join(os.path.dirname(HERE), 'src', 'settings_table.inc')
TOKEN = re.compile(r'\s+|//[^\n]*|"((?:[^"\\]|\\.)*)"|([A-Za-z_][\w:]*)|([-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?f?)|(.)', re.S)
FIELDS = 'page section key label help type def min max step choices restart changed value words format'.split()


def parts(text, at):
    """The top-level parts of the { } that opens at text[at], each a list of tokens (kind, value), and where it ends."""
    out, cur, depth = [], [], 0
    while True:
        m = TOKEN.match(text, at)
        at = m.end()
        if m[1] is not None:
            tok = ('s', m[1])
        elif m[2]:
            tok = ('i', m[2])
        elif m[3]:
            tok = ('n', m[3])
        elif m[4]:
            tok = ('p', m[4])
        else:
            continue
        if tok[0] == 'p' and tok[1] in '{([':
            depth += 1
            if depth == 1:
                continue
        elif tok[0] == 'p' and tok[1] in '})]':
            depth -= 1
            if not depth:
                if cur:
                    out.append(cur)
                return out, at
        elif tok == ('p', ',') and depth == 1:
            out.append(cur)
            cur = []
            continue
        cur.append(tok)


def text_of(tokens):
    """Adjacent string literals as one, still escaped; each keeps its own quotes, for "\\0" before a digit."""
    assert all(k == 's' for k, _ in tokens), tokens
    return [v for _, v in tokens]


def plain(tokens):
    return ''.join(text_of(tokens))


def quoted(pieces):
    return ' '.join('"%s"' % p for p in pieces) if pieces else 'nullptr'


def read(rel):
    with open(os.path.join(SRC, rel), encoding='utf-8') as h:
        return h.read()


def settings():
    out = []
    for base, _, files in os.walk(SRC):
        for f in sorted(files):
            if not f.endswith('.cpp'):
                continue
            rel = os.path.relpath(os.path.join(base, f), SRC).replace(os.sep, '/')
            t = read(rel)
            for m in re.finditer(r'\bSetting (g_\w+)\s*\{', t):
                p, _ = parts(t, m.end() - 1)
                s = dict(zip(FIELDS, p), file=rel, name=m[1])
                for what in ('words', 'format'):
                    a = re.search(r'\b%s\.%s = ((?:\s*"(?:[^"\\]|\\.)*")+);' % (m[1], what), t)
                    if a:
                        s[what] = [('s', x) for x in re.findall(r'"((?:[^"\\]|\\.)*)"', a[1])]
                out.append(s)
    return out


def build():
    rows, all_ = [], settings()
    options = read('menu/options.cpp')
    needs = {}
    at = options.index('} kKeys[] = ')
    for k in parts(options, options.index('{', at + 5))[0]:
        s = [v for kind, v in k if kind == 's']
        needs[s[0], s[1]] = s[2]
    weapon = read('modes/weapon.cpp')
    kinds = [plain([k for k in p if k[0] == 's']) for p in parts(weapon, weapon.index('{', weapon.index('kKinds[] = ')))[0]]
    run_time = {('Display', 'resolution'): 'kResolution', ('text', 'font'): 'kFonts'}
    for s in all_:
        get = lambda k: s.get(k)
        page = s['page'][0][1].split('::')[-1]
        if page == 'kCount':        # on no page: the menu's own notes
            continue
        section, key = plain(s['section']), plain(s['key'])
        number = lambda k: str(len(kinds)) if s[k] == [('i', 'kCount')] else s[k][0][1]
        for k in ('def', 'min', 'max', 'step'):
            assert len(s[k]) == 1 and (s[k][0][0] == 'n' or s[k][0][1] == 'kCount'), (s['file'], s['name'], k, s[k])
        strings = lambda k: text_of(get(k)) if get(k) and get(k)[0][0] == 's' else []
        choices, words, source = strings('choices'), strings('words'), run_time.get((section, key), 'kFixed')
        if key == 'prompts':
            words = ['auto\\0', 'keyboard\\0', 'xbox\\0', 'playstation\\0', 'nintendo\\0']
            assert '"auto\\0keyboard\\0xbox\\0playstation\\0nintendo\\0"' in options
        if key == 'starting_weapon':
            assert '(g_words += k.who)' in weapon and 'std::string("game")' in weapon
            choices, words = ['Picked in the game\\0'] + [k + '\\0' for k in kinds], ['game\\0'] + [k + '\\0' for k in kinds]
        type_ = s['type'][0][1].split('::')[-1]
        if type_ == 'kChoice' and source == 'kFixed':
            n = ''.join(choices).count('\\0')
            assert n == float(number('max').rstrip('f')) + 1, (key, n)
            assert not words or ''.join(words).count('\\0') == n, key
        restart = get('restart') == [('i', 'true')]
        rows.append(dict(page=page, section=section, key=key, line='{Page::%s, "%s", "%s", %s, %s, Type::%s, %s, %s, %s, %s, %s, %s, %s, %s, Source::%s, %s}' % (
            page, section, key, quoted(text_of(s['label'])), quoted(text_of(s['help'])), type_, *(number(k) for k in ('def', 'min', 'max', 'step')),
            quoted(choices), quoted(words), quoted(strings('format')), 'true' if restart else 'false', source,
            quoted([needs[section, key]] if (section, key) in needs else []))))
    index = {(r['page'], r['section'], r['key']): i for i, r in enumerate(rows)}
    groups, used = [], set()
    for p in parts(options, options.index('{', options.index('kPlans[] = ')))[0]:
        body = ' '.join('"%s"' % v if k == 's' else v for k, v in p)
        q = parts(body, 0) if body.startswith('{') else None
        assert q, body
        page, _, name, help_, open_, _, items = q[0]
        page = page[0][1].split('::')[-1]
        found = []
        inner = ' '.join('"%s"' % v if k == 's' else v for k, v in items)
        for it in parts(inner, 0)[0]:
            s = [v for k, v in it if k == 's']
            i = index.pop((page, s[0], s[1]), None)
            assert i is not None, 'the menu lists [%s] %s, which no module has' % (s[0], s[1])
            found.append(i)
        groups.append('{Page::%s, %s, %s, %s, {%s}}' % (page, quoted(text_of(name)), quoted(text_of(help_)), open_[0][1], ', '.join(map(str, found))))
    for (page, section, key), i in index.items():      # added since the groups were made: the menu shows it under its section
        groups.append('{Page::%s, "%s", "", true, {%d}}' % (page, section[0].upper() + section[1:].replace('_', ' '), i))
    ready = re.search(r'kApplicationId = "(\d*)";', read('core/discord.cpp')) if os.path.exists(os.path.join(SRC, 'core', 'discord.cpp')) else None
    return ('// Made by tools\\gen_settings.py from the sources of the DLL. Do not edit.\n// %d settings, %d groups\nconst Setting kSettings[] = {\n    %s,\n};\n'
            'const Group kGroups[] = {\n    %s,\n};\nconstexpr bool kDiscord = %s;  // the DLL has an application id\n' % (len(rows), len(groups), ',\n    '.join(r['line'] for r in rows), ',\n    '.join(groups), 'true' if ready and ready[1] else 'false')), len(rows), len(groups)


def main():
    text, n, g = build()
    if '--check' in sys.argv:
        with open(OUT, encoding='utf-8') as h:
            same = h.read() == text
        print('the settings table fits the DLL (%d settings)' % n if same else 'the DLL has changed: run gen_settings.py and build the launcher again')
        return not same
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as h:
        h.write(text)
    print('%d settings in %d groups' % (n, g))
    return 0


if __name__ == '__main__':
    sys.exit(main())
