#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 JokanderX
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the proposed Winix Copy source without opening private local evidence.

Shares the reviewed Markdown/image checks used by Winix Explorer.
"""
import argparse
import hashlib
import json
from pathlib import Path
import posixpath
import re
import struct
import urllib.parse
import xml.etree.ElementTree as ET
from public_source import inventory, private

ROOT = Path(__file__).resolve().parent.parent
MEDIA = {'.png', '.jpg', '.jpeg', '.gif', '.webp', '.bmp', '.tiff', '.tif', '.avif', '.heic', '.heif',
         '.mp4', '.mov', '.mkv', '.webm', '.avi', '.mp3', '.wav', '.flac', '.ogg', '.m4a', '.pdf', '.docx', '.xlsx', '.pptx'}
FONTS = {
    'assets/fonts/selawk.ttf': 'e9d98518d8ac2817782a9a382430463a2e0793ea68350b695bb727d9a830ee1c',
    'assets/fonts/selawksl.ttf': '8620960344f12093482cded984a1aafa5a57d24cbf7e9299da125ccf0e9d4102',
}
SECRET_PATTERNS = {
    'GitHub token': rb'\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{40,})\b',
    'private key': rb'-----BEGIN (?:OPENSSH |RSA |EC |DSA |ENCRYPTED )?PRIVATE KEY-----',
    'AWS access ID': rb'\b(?:AKIA|ASIA)[A-Z0-9]{16}\b',
    'API key': rb'\bsk-(?:proj-|svcacct-)?[A-Za-z0-9_-]{40,}\b',
}

def heading_ids(text):
    seen, result = {}, set()
    for heading in re.findall(r'^#{1,6}\s+(.+?)\s*#*$', text, re.MULTILINE):
        label = re.sub(r'<[^>]+>', '', heading)
        label = re.sub(r'[^\w -]', '', label.lower()).replace(' ', '-')
        count = seen.get(label, 0)
        seen[label] = count + 1
        result.add(label + (('-' + str(count)) if count else ''))
    return result

def png_metadata_errors(data):
    """Reject private metadata and malformed/trailing data in reviewed screenshots."""
    if not data.startswith(b'\x89PNG\r\n\x1a\n'):
        return ['invalid PNG screenshot']
    errors, offset = [], 8
    while offset + 12 <= len(data):
        length = struct.unpack('>I', data[offset:offset + 4])[0]
        kind = data[offset + 4:offset + 8]
        end = offset + 12 + length
        if end > len(data):
            return errors + ['malformed PNG screenshot']
        if kind in (b'eXIf', b'tEXt', b'iTXt', b'zTXt'):
            errors.append('unreviewed PNG metadata')
        if kind == b'IEND':
            return errors + (['trailing PNG screenshot data'] if end != len(data) else [])
        offset = end
    return errors + ['missing PNG screenshot end']

def jpeg_metadata_errors(data):
    """Check the marker structure and reject private JPEG metadata without decoding."""
    if not data.startswith(b'\xff\xd8') or not data.endswith(b'\xff\xd9'):
        return ['invalid or truncated JPEG screenshot']
    errors, offset = [], 2
    while offset < len(data):
        if data[offset] != 0xff:
            return errors + ['malformed JPEG screenshot header']
        while offset < len(data) and data[offset] == 0xff:
            offset += 1
        if offset + 3 > len(data):
            return errors + ['truncated JPEG screenshot header']
        marker = data[offset]
        offset += 1
        length = struct.unpack('>H', data[offset:offset + 2])[0]
        if length < 2 or offset + length > len(data):
            return errors + ['malformed JPEG screenshot segment']
        payload = data[offset + 2:offset + length]
        if marker == 0xfe or (0xe0 <= marker <= 0xef and not (
                (marker == 0xe0 and payload.startswith((b'JFIF\0', b'JFXX\0')))
                or (marker == 0xe2 and payload.startswith(b'ICC_PROFILE\0'))
                or (marker == 0xee and payload.startswith(b'Adobe')))):
            errors.append('unreviewed JPEG metadata')
        if marker == 0xda:
            return errors
        offset += length
    return errors + ['missing JPEG screenshot scan']

def check(root):
    names = inventory(root)
    public = set(names)
    errors, fonts, screenshots, texts = [], [], [], {}
    approval_path = root / 'tools/approved-artwork.json'
    approvals = json.loads(approval_path.read_text()) if approval_path.is_file() else {}
    for name in names:
        if private(name):
            errors.append(f'{name}: local-only file proposed for publication')
            continue
        p = root / name
        if p.is_symlink():
            errors.append(f'{name}: source exports must not follow symlinks')
            continue
        suffix = p.suffix.lower()
        screenshot = bool(re.fullmatch(r'docs/images/screenshots/[a-z0-9][a-z0-9-]*\.(?:png|jpg)', name))
        if suffix in MEDIA and not screenshot:
            errors.append(f'{name}: unapproved media or document')
            continue
        data = p.read_bytes()
        if name in FONTS:
            if hashlib.sha256(data).hexdigest() != FONTS[name]:
                errors.append(f'{name}: upstream font checksum mismatch')
            fonts.append(name)
            continue
        if screenshot:
            if approvals.get('readme_screenshots', {}).get(name) != hashlib.sha256(data).hexdigest():
                errors.append(f'{name}: screenshot requires a matching privacy-review digest')
            inspect = png_metadata_errors if suffix == '.png' else jpeg_metadata_errors
            errors.extend(f'{name}: {error}' for error in inspect(data))
            screenshots.append(name)
            continue
        if b'\0' in data[:8000]:
            errors.append(f'{name}: unexpected binary file')
            continue
        for kind, pattern in SECRET_PATTERNS.items():
            if re.search(pattern, data):
                errors.append(f'{name}: possible {kind}; value withheld')
        allowed_examples = {b'user', b'test', b'example', b'runner'}
        if name.startswith('tests/') or name == 'src/main.cpp':
            allowed_examples.add(b'Backup')
        if any(match.group(1) not in allowed_examples
               for match in re.finditer(rb'/(?:home|media)/([A-Za-z0-9_.-]+)/', data)):
            errors.append(f'{name}: workstation-specific absolute path')
        try:
            content = data.decode('utf-8')
        except UnicodeDecodeError:
            errors.append(f'{name}: unexpected non-UTF-8 source')
            continue
        if suffix == '.svg':
            try:
                svg = ET.fromstring(content)
                tags = {node.tag.rsplit('}', 1)[-1] for node in svg.iter()}
                if tags & {'script', 'foreignObject', 'image'}:
                    errors.append(f'{name}: unreviewed active or embedded SVG content')
            except ET.ParseError:
                errors.append(f'{name}: invalid SVG')
        if suffix == '.md':
            texts[name] = content
    links = 0
    for name, content in texts.items():
        for match in re.finditer(r'!?\[[^\]\n]*\]\(([^)\n]+)\)', content):
            raw = match.group(1).strip()
            raw = raw[1:raw.index('>')] if raw.startswith('<') and '>' in raw else raw.split(' "', 1)[0]
            if re.match(r'^[a-zA-Z][a-zA-Z0-9+.-]*:', raw):
                continue
            path, separator, fragment = raw.partition('#')
            path = urllib.parse.unquote(path)
            if not path and not fragment:
                continue
            target = posixpath.normpath(posixpath.join(str(Path(name).parent), path)) if path else name
            links += 1
            if target.startswith(('../', '/')) or private(target):
                errors.append(f'{name}: local/private link target {path}')
            elif target not in public and target != '.' and not any(x.startswith(target.rstrip('/') + '/') for x in names):
                errors.append(f'{name}: unavailable public link target {path}')
            elif fragment and target in texts and urllib.parse.unquote(fragment) not in heading_ids(texts[target]):
                errors.append(f'{name}: unavailable Markdown heading {target}#{fragment}')
    return {'files_checked': len(names), 'markdown_links_checked': links,
            'verified_fonts': fonts, 'approved_readme_screenshots': screenshots,
            'errors': errors}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=ROOT)
    parser.add_argument('--json', type=Path)
    args = parser.parse_args()
    report = check(args.root.resolve())
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    raise SystemExit(bool(report['errors']))


if __name__ == '__main__':
    main()
