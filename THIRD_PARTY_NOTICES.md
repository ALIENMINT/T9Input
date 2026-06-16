# Third-Party Notices

T9Input contains or uses the projects below. Third-party works retain their
original copyright and license. The T9Input GPL-3.0-only license does not
replace those licenses.

## librime

- Project: Rime Input Method Engine / librime
- Source: https://github.com/rime/librime
- Pinned source commit: `d71168e9e8c8392ed219dca011dbc76b80727d6c`
- Distributed binary: official librime 1.17.0 Windows clang x64 release
- Copyright: Copyright (c) 2014, RIME Developers
- License: BSD-3-Clause, reproduced in `LICENSES/BSD-3-Clause-librime.txt`

The Windows release package contains `Rime/rime.dll`.

## rime_wanxiang

- Project: 万象拼音 / rime_wanxiang
- Source: https://github.com/amzxyz/rime_wanxiang
- Pinned source commit: `403c45c0e260e53fd8b73d7c08750efb626ab95d`
- License: CC BY 4.0, reproduced in `LICENSES/CC-BY-4.0-wanxiang.txt`

T9Input redistributes the `zi` and `jichu` dictionaries. T9Input's
`t9input_wanxiang.schema.yaml` and `t9input_wanxiang.dict.yaml` adapt these
dictionaries for numeric-keypad T9 input. Changes include a T9 spelling
algebra, a six-item menu, and T9Input-specific schema and dictionary names.

## rime-ice

- Project: 雾凇拼音 / rime-ice
- Source: https://github.com/iDvel/rime-ice
- Pinned source commit: `82c0298031254299cf1265dad4ae7dd54013fdb7`
- License: GPL-3.0-only, reproduced in `LICENSES/GPL-3.0-only-rime-ice.txt`

The build process uses `cn_dicts/8105.dict.yaml` and
`cn_dicts/base.dict.yaml` to generate `Data/Dictionaries/T9Input-core.bin`,
the compact native fallback dictionary.

## Corresponding dictionary source

Each binary release should be published together with the matching
`T9Input-corresponding-source.zip`. It contains the exact dictionary source,
configuration, notices, and build tooling used for the bundled dictionaries.
