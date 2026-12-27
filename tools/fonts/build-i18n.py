#!/usr/bin/env python3
"""生成翻译表，可选用 Google Fonts 仓库里的 Noto Sans SC 重建字库。"""
import argparse
import ast
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
OS = ROOT / 'components/figos'
FONTS = OS / 'assets/fonts'
# google/fonts d50d12f162efc7bde4ce60f64b03949c56c9f317，fonttools 4.67.0
SC_SHA256 = 'a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da'


def read_table():
    words = {}
    for path in sorted(Path(__file__).parent.glob('*.tsv')):
        for i, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
            if not line or line.startswith('#'):
                continue
            # 旧表的第三列留作备份，不进入固件或字库。
            key, cn, *_ = line.replace(r'\n', '\n').split('\t')
            if not key or not cn or words.get(key, cn) != cn:
                raise ValueError(f'{path}:{i}: 空字段或译文冲突：{key!r}')
            # 包括倒计时的 %T，避免翻译改变 printf 实参的顺序或类型。
            fmt = re.compile(r'%(?:%|[-+ #0]*[\d.*]*(?:hh|ll|[hlzjt])?[diouxXeEfFgGaAcspnT])')
            if fmt.findall(key) != fmt.findall(cn):
                raise ValueError(f'{path}:{i}: 格式占位符不一致：{key!r}')
            words[key] = cn
    return words


def make_font(repo, chars):
    from fontTools import subset
    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont

    directory = repo / 'ofl' / 'notosanssc'
    src = directory / 'NotoSansSC[wght].ttf'
    if hashlib.sha256(src.read_bytes()).hexdigest() != SC_SHA256:
        raise ValueError(f'源字体校验失败：{src}')
    font = TTFont(src, recalcTimestamp=False)
    opts = subset.Options()
    opts.hinting = False
    opts.layout_features = []
    sub = subset.Subsetter(options=opts)
    sub.populate(unicodes=chars)
    sub.subset(font)
    instantiateVariableFont(font, {'wght': 500}, inplace=True)
    font.recalcTimestamp = False
    font.save(FONTS / 'FigSC.ttf')
    (FONTS / 'Noto-OFL.txt').write_bytes((directory / 'OFL.txt').read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fonts', type=Path, help='本地 google/fonts 仓库路径')
    args = parser.parse_args()
    words = read_table()
    src = [*OS.glob('*/*.c'), *(ROOT / 'apps').glob('*/*.c')]
    literals = set()
    for file in src:
        for s in re.findall(r'fig_tr\(\s*("(?:\\.|[^"\\])*")\s*\)', file.read_text(encoding='utf-8')):
            literals.add(ast.literal_eval(s))
    missing = literals - words.keys() - {'Wi-Fi', 'UTC', ''}
    if missing:
        raise ValueError(f'缺少译文：{sorted(missing)}')
    table = ''.join('    { ' + ', '.join(json.dumps(s, ensure_ascii=False) for s in (key, words[key])) + ' },\n'
                    for key in sorted(words))
    (OS / 'core/translations.inc').write_text(table, encoding='utf-8')
    print(f'翻译条目：{len(words)}，直接引用：{len(literals)}')
    if args.fonts:
        from fontTools.ttLib import TTFont
        latin = TTFont(next(FONTS.glob('GoogleSansFlex-w450-wd110-op14.ttf'))).getBestCmap()
        labels = '简体中文' + ''.join(words.values())
        chars = {ord(c) for c in labels if ord(c) >= 256} - latin.keys()
        make_font(args.fonts, chars)
        path = FONTS / 'FigSC.ttf'
        missing = chars - TTFont(path).getBestCmap().keys()
        if missing:
            raise ValueError(f'SC 缺字：{"".join(map(chr, sorted(missing)))}')
        print(f'SC：{len(chars)} 个字符，{path.stat().st_size} 字节')


if __name__ == '__main__':
    main()
