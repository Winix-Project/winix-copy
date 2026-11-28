# SPDX-FileCopyrightText: 2026 JokanderX
# SPDX-License-Identifier: GPL-3.0-or-later
"""Product identity and descriptions shared by the DEB and RPM builders."""
from pathlib import Path
import textwrap
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parent.parent
METAINFO = 'assets/org.winix.Copy.metainfo.xml'


def product_metadata():
    component = ET.parse(ROOT / METAINFO).getroot()
    release = component.find('./releases/release')
    result = {key: component.findtext(tag, '').strip() for key, tag in {
        'id': 'id', 'name': 'name', 'package': 'pkgname', 'developer': 'developer/name',
        'license': 'project_license', 'summary': 'summary', 'email': 'update_contact'}.items()}
    result['description'] = [' '.join(''.join(p.itertext()).split()) for p in component.findall('./description/p')]
    result['urls'] = {node.get('type'): node.text for node in component.findall('url')}
    result['version'] = release.get('version')
    result['date'] = release.get('date')
    result['channel'] = 'Beta' if release.get('type') == 'development' else 'stable'
    result['debian_version'] = result['version'] + ('~beta' if result['channel'] == 'Beta' else '')
    result['rpm_release'] = '0.1.beta' if result['channel'] == 'Beta' else '1'
    if not all(result[key] for key in ['id', 'name', 'package', 'developer', 'license', 'summary', 'email', 'description']):
        raise ValueError('Incomplete product metadata')
    return result


def debian_description(product=None):
    product = product or product_metadata()
    paragraphs = ['\n'.join(' ' + line for line in textwrap.wrap(p, 78)) for p in product['description']]
    return product['summary'] + '\n' + '\n .\n'.join(paragraphs) + '\n'


def rpm_description(product=None):
    product = product or product_metadata()
    return '\n\n'.join(textwrap.fill(p, width=78) for p in product['description'])


def maintainer(product=None):
    product = product or product_metadata()
    return product['developer'] + ' <' + product['email'] + '>'


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--display-version', action='store_true')
    parser.add_argument('--product-version', action='store_true')
    args = parser.parse_args()
    product = product_metadata()
    if args.display_version:
        print(product['version'] + (' Beta' if product['channel'] == 'Beta' else ''))
    elif args.product_version:
        print(product['version'])
    else:
        parser.error('Select --display-version or --product-version')
