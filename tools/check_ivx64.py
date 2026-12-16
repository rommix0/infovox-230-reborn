"""Check that a 64-bit build of ivxsay speaks exactly like the 32-bit build.

The 32-bit build is verified sample for sample against the original DLL (make test).
This script speaks the same texts with both builds over every language file, voice and
a range of settings, and requires byte-identical WAV files.

Usage: python tools/check_ivx64.py [build/ivxsay.exe] [build64/ivxsay.exe]
Run from the repository root.
"""
import hashlib
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def harness_texts():
    """{file: bytes} from the langs[] table of tests/harness.c (cp1252 bytes)"""
    src = open(os.path.join('tests', 'harness.c'), encoding='latin-1').read()
    body = src[src.index('const Lang langs[] = {'):]
    body = body[:body.index('\n};')]
    out = {}
    for m in re.finditer(r'\{"(\w+\.ivx)",((?:\s*"(?:[^"\\]|\\.)*")+)\}', body):
        lits = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2))
        b = b''
        for s in lits:
            i = 0
            while i < len(s):
                if s[i] != '\\':
                    b += s[i].encode('latin-1')
                    i += 1
                elif s[i + 1] == 'x':
                    h = re.match(r'[0-9a-fA-F]+', s[i + 2:]).group(0)
                    b += bytes([int(h, 16)])
                    i += 2 + len(h)
                else:
                    b += {'n': b'\n', 't': b'\t', 'r': b'\r', '"': b'"', '\\': b'\\'}[s[i + 1]]
                    i += 2
        out[m.group(1)] = b
    return out


STRESS = (b"1234567890 12,5% 3.14159 -42 +7 1/2 3x4=12 100000000 0.001 17:45:30 2026-12-14\n"
          b"A B C D E F G H I J K L M N O P Q R S T U V W X Y Z. a.b.c. U.S.A. e.g. i.e. etc.\n"
          b"Hello!!! What??? Wait... yes; no: maybe - (brackets) [square] {curly} <angle> \"quoted\" 'single'\n"
          b"user@example.com http://www.example.com/path?x=1&y=2 C:\\dir\\file.txt #hash $100 50% a*b a+b a/b\n"
          b"Supercalifragilisticexpialidocious pneumonoultramicroscopicsilicovolcanoconiosis "
          b"antidisestablishmentarianism floccinaucinihilipilification.\n"
          b"ALL CAPITALS HERE. MiXeD cAsE wOrDs. x y z. Mr. Mrs. Dr. St. No. 5, vol. 3, pp. 12-15.\n"
          b"\xe5\xe4\xf6 \xc5\xc4\xd6 \xe9\xe8\xea\xeb \xfc\xdf \xf1 \xe7 \xf8\xe6 \xfe\xf0 \xa3 \xa7 \xb0 \xbd.\n"
          b"One. Two, three; four: five! Six? Seven... Eight - nine (ten).\n")

# (name, ivxsay options)
CONFIGS = [
    ('default', []),
    ('v1', ['-v', '1']), ('v2', ['-v', '2']), ('v3', ['-v', '3']), ('v4', ['-v', '4']),
    ('pitch', ['-p', '80', '-r', '20', '-f', '70']),
    ('low', ['-p', '10', '-r', '90', '-f', '5', '-v', '1']),
    ('fast', ['-F', '250']), ('slow', ['-F', '40']), ('vfast', ['-F', '600', '-v', '3']),
    ('8k', ['-s', '8000']), ('11k', ['-s', '11025', '-v', '1']), ('16k', ['-s', '16000']),
    ('44k', ['-s', '44100', '-v', '2']), ('48k', ['-s', '48000', '-F', '150']),
    ('mode0', ['-m', '0']),
]


def main():
    say32 = sys.argv[1] if len(sys.argv) > 1 else os.path.join('build', 'ivxsay.exe')
    say64 = sys.argv[2] if len(sys.argv) > 2 else os.path.join('build64', 'ivxsay.exe')
    say32, say64 = os.path.abspath(say32), os.path.abspath(say64)
    for say in (say32, say64):
        if not os.path.exists(say):
            sys.exit('missing %s (build both: make, then make ARCH=64)' % say)
    texts = harness_texts()
    every = b'\n'.join(texts[k] for k in sorted(texts))
    fails = runs = 0
    with tempfile.TemporaryDirectory() as tmp:
        tf = os.path.join(tmp, 'text.txt')

        def speak(say, lang, opts, text):
            out = os.path.join(tmp, 'o.wav')
            open(tf, 'wb').write(text)
            if os.path.exists(out):
                os.remove(out)
            r = subprocess.run([say, '-l', lang, '-e', 'cp1252', '-i', tf, '-o', out] + opts,
                               capture_output=True)
            data = open(out, 'rb').read() if os.path.exists(out) else b''
            return r.returncode, hashlib.sha256(data).hexdigest(), len(data)

        for folder in ('bin', 'ivx22'):
            for f in sorted(os.listdir(folder)):
                if not f.endswith('.ivx'):
                    continue
                lang = os.path.join(folder, f)
                bad = 0
                jobs = [(n, o, texts.get(f, every)) for n, o in CONFIGS]
                jobs.append(('stress', [], STRESS))
                jobs.append(('stress-v3', ['-v', '3', '-F', '180'], STRESS))
                jobs.append(('every', [], every))
                jobs.append(('every-m0', ['-m', '0', '-v', '1'], every + b'\n' + STRESS))
                for name, opts, text in jobs:
                    a = speak(say32, lang, opts, text)
                    b = speak(say64, lang, opts, text)
                    runs += 1
                    if a != b or a[2] <= 44:
                        bad += 1
                        print('%s %-10s DIFFERENT 32=%s 64=%s' % (lang, name, a, b))
                fails += bad
                print('%-20s %s' % (lang, 'identical' if bad == 0 else '%d differ' % bad))
    print('\n%d comparisons, %d failures' % (runs, fails))
    return 1 if fails else 0


sys.exit(main())
