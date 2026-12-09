#!/usr/bin/env python3
"""Builds the plugin's editor texts (Content/Localization/DreamDynamicWorld) without opening the editor.

    python build_locres.py                   check the translations and write the files
    python build_locres.py --check           write nothing; fail when a translation or a file is out of date
    python build_locres.py --verify FILE     work out the hashes in any .locres again (the engine's own, say) and compare

The English is in the code: LOCTEXT("Key", "Text") in the files of SOURCES, for the target DreamDynamicWorld. The names
and tooltips of the Dream World Panel's settings are the engine's own texts, under its own namespaces and keys
(UObjectDisplayNames / UObjectToolTips, "Struct:Property"); their English, as the engine reads it from the code, is in
settings-en.json, which the test DreamWorld.Tuning.Texts writes anew when the code has changed. They go into the targets
DreamDynamicWorldPropertyNames and DreamDynamicWorldToolTips, which the editor loads as it does its own (the names only
while it shows properties' names translated). Every text needs a translation in each <culture>.json here,
{namespace: {key: text}}, with the same {0} ... in it. A text that is no longer in the code is an error too. Give a text
a new key when its meaning changes: a translation cannot tell that its English has.

The format is the engine's (TextLocalizationResource.cpp, version 3; TextKey.cpp for the keys' hashes). The engine looks a
text up by the hashes in the file and drops a translation whose English has another CRC, without a word, so both are worked
out again from the finished bytes here. The English goes in as well, or switching back to it would leave the others.
"""
import argparse
import json
import re
import struct
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parents[1]
OUT = PLUGIN / 'Content' / 'Localization'
CODE_TARGET = 'DreamDynamicWorld'
FIELDS = HERE / 'settings-en.json'
# The targets the fields' namespaces go into.
FIELD_TARGETS = {'UObjectDisplayNames': 'DreamDynamicWorldPropertyNames', 'UObjectToolTips': 'DreamDynamicWorldToolTips'}
NATIVE = 'en'
CULTURES = ['zh-Hans']
EDITOR = 'Source/DreamWorldEditor/Private/'
SOURCES = [EDITOR + name for name in (
    'DreamSkyDetails.cpp', 'DreamTuningCatalog.cpp', 'DreamTuningModel.cpp', 'DreamTuningMoments.cpp', 'DreamTuningPanel.cpp', 'DreamTuningSunWays.cpp',
    'DreamWorldEditorMenu.cpp', 'DreamWorldEditorModule.cpp')]

LOCRES_MAGIC = struct.pack('<4I', 0x7574140E, 0xFC034A67, 0x9D90154A, 0x1B7F37C3)
LOCMETA_MAGIC = struct.pack('<4I', 0xA14CEE4F, 0x83554868, 0xBD464C6C, 0x7C50DA70)

# ---- Hashes

MASK = (1 << 64) - 1
K0, K1, K2 = 0xC3A5C85C97CB3127, 0xB492B66FBE98F273, 0x9AE16A3B2F90404F
K_MUL = 0x9DDFEA08EB382D69


def rotate(v, shift):
    return ((v >> shift) | (v << (64 - shift))) & MASK


def shift_mix(v):
    return v ^ (v >> 47)


def swap(v):
    return int.from_bytes((v & MASK).to_bytes(8, 'little'), 'big')


def hash_16(u, v, mul=K_MUL):
    a = shift_mix(((u ^ v) * mul) & MASK)
    b = shift_mix(((v ^ a) * mul) & MASK)
    return (b * mul) & MASK


def city_hash_64(data):
    """Google's CityHash64 (version 1.1), as the engine's CityHash64."""
    n = len(data)

    def f32(i):
        return int.from_bytes(data[i:i + 4], 'little')

    def f64(i):
        return int.from_bytes(data[i:i + 8], 'little')

    if n <= 16:
        if n >= 8:
            mul = (K2 + n * 2) & MASK
            a, b = (f64(0) + K2) & MASK, f64(n - 8)
            return hash_16((rotate(b, 37) * mul + a) & MASK, ((rotate(a, 25) + b) * mul) & MASK, mul)
        if n >= 4:
            return hash_16((n + (f32(0) << 3)) & MASK, f32(n - 4), (K2 + n * 2) & MASK)
        if n > 0:
            y, z = data[0] + (data[n >> 1] << 8), n + (data[n - 1] << 2)
            return (shift_mix(((y * K2) ^ (z * K0)) & MASK) * K2) & MASK
        return K2
    if n <= 32:
        mul = (K2 + n * 2) & MASK
        a, b = (f64(0) * K1) & MASK, f64(8)
        c, d = (f64(n - 8) * mul) & MASK, (f64(n - 16) * K2) & MASK
        return hash_16((rotate((a + b) & MASK, 43) + rotate(c, 30) + d) & MASK, (a + rotate((b + K2) & MASK, 18) + c) & MASK, mul)
    if n <= 64:
        mul = (K2 + n * 2) & MASK
        a, b = (f64(0) * K2) & MASK, f64(8)
        c, d = f64(n - 24), f64(n - 32)
        e, f = (f64(16) * K2) & MASK, (f64(24) * 9) & MASK
        g, h = f64(n - 8), (f64(n - 16) * mul) & MASK
        u = (rotate((a + g) & MASK, 43) + (rotate(b, 30) + c) * 9) & MASK
        v = (((a + g) ^ d) + f + 1) & MASK
        w = (swap((u + v) * mul) + h) & MASK
        x = (rotate((e + f) & MASK, 42) + c) & MASK
        y = ((swap((v + w) * mul) + g) * mul) & MASK
        z = (e + f + c) & MASK
        a = (swap((x + z) * mul + y) + b) & MASK
        return ((shift_mix(((z + a) * mul + d + h) & MASK) * mul) + x) & MASK

    def weak(i, a, b):
        w, x, y, z = f64(i), f64(i + 8), f64(i + 16), f64(i + 24)
        a = (a + w) & MASK
        b = rotate((b + a + z) & MASK, 21)
        c = a
        a = (a + x + y) & MASK
        b = (b + rotate(a, 44)) & MASK
        return (a + z) & MASK, (b + c) & MASK

    x = f64(n - 40)
    y = (f64(n - 16) + f64(n - 56)) & MASK
    z = hash_16((f64(n - 48) + n) & MASK, f64(n - 24))
    v = weak(n - 64, n, z)
    w = weak(n - 32, (y + K1) & MASK, x)
    x = (x * K1 + f64(0)) & MASK
    for i in range(0, (n - 1) & ~63, 64):
        x = (rotate((x + y + v[0] + f64(i + 8)) & MASK, 37) * K1) & MASK
        y = (rotate((y + v[1] + f64(i + 48)) & MASK, 42) * K1) & MASK
        x ^= w[1]
        y = (y + v[0] + f64(i + 40)) & MASK
        z = (rotate((z + w[0]) & MASK, 33) * K1) & MASK
        v = weak(i, (v[1] * K1) & MASK, (x + w[0]) & MASK)
        w = weak(i + 32, (z + w[1]) & MASK, (y + f64(i + 16)) & MASK)
        z, x = x, z
    return hash_16((hash_16(v[0], w[0]) + shift_mix(y) * K1 + z) & MASK, (hash_16(v[1], w[1]) + x) & MASK)


def key_hash(text):
    """FTextKey's hash of a namespace or a key (an empty one has none)."""
    if not text:
        return 0
    h = city_hash_64(text.encode('utf-16-le'))
    return ((h & 0xFFFFFFFF) + (h >> 32) * 23) & 0xFFFFFFFF


def text_crc(text):
    """FCrc::StrCrc32: each UTF-16 unit as four bytes."""
    units = struct.unpack('<%dH' % (len(text.encode('utf-16-le')) // 2), text.encode('utf-16-le'))
    return zlib.crc32(struct.pack('<%dI' % len(units), *units))


# ---- The files

def string_bytes(text):
    """An FString: its length, negative when it is UTF-16."""
    if text.isascii():
        return struct.pack('<i', len(text) + 1) + text.encode('ascii') + b'\0'
    data = text.encode('utf-16-le')
    return struct.pack('<i', -(len(data) // 2 + 1)) + data + b'\0\0'


def locres_bytes(texts):
    """texts: {(namespace, key): (English, translation)}. The same texts give the same bytes."""
    table, counts, body = {}, [], b''
    namespaces = sorted({namespace for namespace, _ in texts})
    for namespace in namespaces:
        keys = sorted(key for n, key in texts if n == namespace)
        body += struct.pack('<I', key_hash(namespace)) + string_bytes(namespace) + struct.pack('<I', len(keys))
        for key in keys:
            english, text = texts[namespace, key]
            index = table.setdefault(text, len(table))
            if index == len(counts):
                counts.append(0)
            counts[index] += 1
            body += struct.pack('<I', key_hash(key)) + string_bytes(key) + struct.pack('<Ii', text_crc(english), index)
    head = LOCRES_MAGIC + struct.pack('<BqII', 3, 16 + 1 + 8 + 4 + 4 + len(body), len(texts), len(namespaces))
    strings = b''.join(string_bytes(text) + struct.pack('<i', count) for text, count in zip(table, counts))
    return head + body + struct.pack('<I', len(table)) + strings


def locmeta_bytes(target, cultures):
    out = LOCMETA_MAGIC + struct.pack('<B', 2) + string_bytes(NATIVE) + string_bytes('%s/%s.locres' % (NATIVE, target))
    return out + struct.pack('<i', len(cultures)) + b''.join(string_bytes(c) for c in cultures) + struct.pack('<I', 0)


def read_locres(data):
    """Yields (namespace, its hash, key, its hash, the English's CRC, the text)."""
    at = 0

    def take(form):
        nonlocal at
        values = struct.unpack_from('<' + form, data, at)
        at += struct.calcsize('<' + form)
        return values if len(values) > 1 else values[0]

    def take_string():
        nonlocal at
        length = take('i')
        size = length if length >= 0 else -length * 2
        raw = data[at:at + size]
        at += size
        return raw[:-1].decode('latin-1') if length > 0 else raw[:-2].decode('utf-16-le')

    if data[:16] != LOCRES_MAGIC or data[16] != 3:
        raise SystemExit('not a version 3 .locres')
    at = 17
    strings_at, total, namespaces = take('qII')
    rows = []
    for _ in range(namespaces):
        namespace_hash, namespace = take('I'), take_string()
        for _ in range(take('I')):
            row_hash, key = take('I'), take_string()
            rows.append((namespace, namespace_hash, key, row_hash, *take('Ii')))
    if at != strings_at or len(rows) != total:
        raise SystemExit('the keys do not end where the strings begin')
    strings, counts = [], []
    for _ in range(take('I')):
        strings.append(take_string())
        counts.append(take('i'))
    used = [0] * len(strings)
    for row in rows:
        used[row[5]] += 1
    if at != len(data) or used != counts:
        raise SystemExit('the strings are not what the keys use')
    return [(*row[:5], strings[row[5]]) for row in rows]


# ---- The texts

STRING = r'"((?:[^"\\\n]|\\.)*)"'
LOCTEXT = re.compile(r'\bLOCTEXT\(\s*%s\s*,\s*%s\s*\)' % (STRING, STRING))
ESCAPE = re.compile(r'\\(.)')


def english_texts():
    texts, faults = {}, []
    for source in SOURCES:
        code = (PLUGIN / source).read_text(encoding='utf-8')
        namespace = re.search(r'#define LOCTEXT_NAMESPACE "([^"]+)"', code)
        if not namespace or not re.search(r'#undef LOCTEXT_NAMESPACE', code):
            faults.append('%s: no LOCTEXT_NAMESPACE, or it is never undefined' % source)
            continue
        found = LOCTEXT.findall(code)
        if len(found) != len(re.findall(r'\bLOCTEXT\(', code)):
            faults.append('%s: a LOCTEXT that is not two plain strings' % source)
        for key, raw in found:
            if ESCAPE.search(raw) and not all(c in '"\\n' for c in ESCAPE.findall(raw)):
                faults.append('%s: %s has an escape this does not know' % (source, key))
            english = ESCAPE.sub(lambda m: '\n' if m[1] == 'n' else m[1], raw)
            if texts.setdefault((namespace[1], key), english) != english:
                faults.append('%s: %s is two different texts' % (namespace[1], key))
    return texts, faults


def translated(culture, english):
    path = HERE / (culture + '.json')
    entries = {(namespace, key): text for namespace, keys in json.loads(path.read_text(encoding='utf-8')).items() for key, text in keys.items()}
    faults = ['%s: %s, %s is not translated' % (culture, *k) for k in english if not entries.get(k)]
    faults += ['%s: %s, %s is not in the code' % (culture, *k) for k in entries if k not in english]
    for k, text in entries.items():
        if k in english and sorted(re.findall(r'\{\w+\}', english[k])) != sorted(re.findall(r'\{\w+\}', text)):
            faults.append('%s: %s, %s has other {arguments} than the English' % (culture, *k))
    return entries, faults


def field_texts():
    """The settings' names and tooltips: {(namespace, key): English}, as DreamWorld.Tuning.Texts wrote them."""
    texts, faults = {}, []
    if not FIELDS.is_file():
        return texts, ['%s is not there: run the test DreamWorld.Tuning.Texts' % FIELDS.name]
    for namespace, keys in json.loads(FIELDS.read_text(encoding='utf-8')).items():
        if namespace not in FIELD_TARGETS:
            faults.append('%s: %s is no namespace of the settings' % (FIELDS.name, namespace))
            continue
        for key, english in keys.items():
            texts[namespace, key] = english
    return texts, faults


def target_of(namespace):
    return FIELD_TARGETS.get(namespace, CODE_TARGET)


def build():
    english, faults = english_texts()
    fields, more = field_texts()
    faults += more
    faults += ['%s, %s is in the code and in %s' % (*k, FIELDS.name) for k in english if k in fields]
    english.update(fields)
    translations = {NATIVE: english}
    for culture in CULTURES:
        translations[culture], more = translated(culture, english)
        faults += more
    files = {}
    if faults:
        return english, files, faults
    for target in sorted({CODE_TARGET, *FIELD_TARGETS.values()}):
        mine = {k: v for k, v in english.items() if target_of(k[0]) == target}
        for culture in [NATIVE] + CULTURES:
            texts = translations[culture]
            data = locres_bytes({k: (mine[k], texts[k]) for k in mine})
            for namespace, namespace_hash, key, row_hash, crc, text in read_locres(data):
                k = (namespace, key)
                assert (namespace_hash, row_hash, crc, text) == (key_hash(namespace), key_hash(key), text_crc(english[k]), texts[k]), k
            files['%s/%s/%s.locres' % (target, culture, target)] = data
        files['%s/%s.locmeta' % (target, target)] = locmeta_bytes(target, [NATIVE] + CULTURES)
    return english, files, faults


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--verify', metavar='FILE')
    args = parser.parse_args()
    if args.verify:
        rows = read_locres(Path(args.verify).read_bytes())
        wrong = sum(key_hash(r[0]) != r[1] for r in rows) + sum(key_hash(r[2]) != r[3] for r in rows)
        lengths = [len(r[2]) * 2 for r in rows]
        print('%d texts, %d hashes wrong; keys of up to 16 / 32 / 64 / more bytes: %d / %d / %d / %d' % (len(rows), wrong,
              sum(n <= 16 for n in lengths), sum(16 < n <= 32 for n in lengths), sum(32 < n <= 64 for n in lengths), sum(n > 64 for n in lengths)))
        return int(wrong != 0)

    english, files, faults = build()
    if not faults and args.check:
        on_disk = {p.relative_to(OUT).as_posix() for p in OUT.rglob('*') if p.is_file()}
        faults += ['%s is out of date: run build_locres.py' % name for name, data in files.items()
                   if not (OUT / name).is_file() or (OUT / name).read_bytes() != data]
        faults += ['%s should not be there' % name for name in sorted(on_disk - set(files))]
    for fault in faults:
        print(fault)
    if faults:
        return 1
    if not args.check:
        for name, data in files.items():
            (OUT / name).parent.mkdir(parents=True, exist_ok=True)
            (OUT / name).write_bytes(data)
    print("%d texts in %d languages, %d targets: %s" % (len(english), 1 + len(CULTURES), 1 + len(FIELD_TARGETS), 'up to date' if args.check else 'written'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
