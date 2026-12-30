"""Verify the JNI contract against optimized DEX and packaged ELF exports."""
import pathlib
import re
import subprocess
import sys
import tempfile
import zipfile

# Class, method, JVM descriptor, access flags. Include native callbacks.
S = 'Ljava/lang/String;'
contracts = {
    'Main': {
        'pipelineCache': (f'({S})V', 'STATIC NATIVE'),
        'listen': ('(J)I', 'STATIC NATIVE'),
        'surface': ('(Ljava/lang/Object;IIIIII)V', 'STATIC NATIVE'),
        'frames': ('()J', 'STATIC NATIVE'),
        'latched': ('()J', 'STATIC NATIVE'),
        'asleep': ('()I', 'STATIC NATIVE'),
        'cameras': (f'({S})V', 'STATIC NATIVE'),
        'forget': ('()V', 'STATIC NATIVE'),
        'lies': ('(I)V', 'STATIC NATIVE'),
        'hold': ('(Z)J', 'STATIC NATIVE'),
        'shot': ('(J[III)V', 'STATIC NATIVE'),
        'vibNext': ('([II)I', 'STATIC NATIVE'),
        'torch': ('(IF)I', 'STATIC'),
    },
    'Gpu': {'hint': ('()I', 'STATIC NATIVE')},
    'Image': {'unpack': (f'(I{S * 4}Lmoe/n4tsu/ash/Image$Ear;){S}', 'STATIC NATIVE')},
    'Image$Ear': {'at': (f'(J{S})Z', 'ABSTRACT')},
    'Session': {
        'open': (f'([{S}[{S}II[I)I', 'STATIC NATIVE'),
        'size': ('(III)V', 'STATIC NATIVE'),
        'reap': ('(I)V', 'STATIC NATIVE'),
        'hang': ('(I)V', 'STATIC NATIVE'),
    },
}
apk, dexdump = sys.argv[1:]
expected_exports = set()
seen = set()
exports = set()
with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(apk) as archive:
    for entry in archive.namelist():
        if re.fullmatch(r'classes\d*\.dex|lib/arm64-v8a/[^/]+\.so', entry):
            path = pathlib.Path(tmp, pathlib.Path(entry).name)
            path.write_bytes(archive.read(entry))
        else:
            continue
        if entry.endswith('.so'):
            output = subprocess.check_output(['readelf', '--dyn-syms', '--wide', path], text=True)
            exports.update(re.findall(r'\bJava_moe_n4tsu_ash_\w+', output))
            continue
        dump = subprocess.check_output([dexdump, path], text=True, errors='replace')
        for block in re.split(r'(?m)^Class #\d+', dump):
            owner = re.search(r"Class descriptor\s*:\s*'Lmoe/n4tsu/ash/([^']+);'", block)
            if not owner or owner[1] not in contracts:
                continue
            cls = owner[1]
            for name, desc, flags in re.findall(
                r"(?m)^\s*name\s*:\s*'([^']+)'\s+type\s*:\s*'([^']+)'\s+access\s*:\s*0x\w+\s+\(([^)]*)\)", block
            ):
                required = contracts[cls].get(name)
                if required is None:
                    continue
                signature, modifiers = required
                actual = set(flags.split())
                if desc != signature or actual & {'STATIC', 'NATIVE', 'ABSTRACT'} != set(modifiers.split()):
                    sys.exit(f'JNI mismatch: {cls}.{name}{desc} ({flags}), expected {required}')
                seen.add((cls, name))
                if 'NATIVE' in actual:
                    expected_exports.add(f'Java_moe_n4tsu_ash_{cls}_{name}')
missing = {(cls, name) for cls, methods in contracts.items() for name in methods} - seen
if missing or expected_exports != exports:
    sys.exit(f'Missing DEX methods: {sorted(missing)}; missing/extra ELF symbols: {sorted(expected_exports ^ exports)}')
print(f'JNI verified: {len(seen)} DEX methods and {len(exports)} ELF entry points')
