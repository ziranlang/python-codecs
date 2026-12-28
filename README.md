# Python codecs

The portable C99 adapters use `ziran/bytes` and `ziran/text` to decode and encode text. `encodings.utf_8` exposes the same functions and classes as the codec registry. Each `getregentry()` call constructs a distinct `CodecInfo`. The reference is CPython 3.13.5 `Lib/encodings/utf_8.py` and `Lib/codecs.py` (PSF license).

`surrogatepass` uses the error registry for UTF-8 and preserves explicit surrogate code points, including adjacent high and low surrogates. The callback accepts UTF-16 and UTF-32 error objects in either byte order. It decodes one code unit from the error start or encodes every surrogate in the error span. The shared text decoder deliberately rejects surrogate code points in normal UTF-8. The Python callback handles them only when requested. The reference is CPython 3.13.5 `codecs.lookup_error` (PSF license). No additional codec is registered.

`namereplace` uses the CPython 3.13.5 character names from [ziran/python-string](../python-string/UNICODE.md). Unnamed characters take the hexadecimal escape specified by the Python error handler. It shares the backslash handler's escape formatter and the existing callback registry, including user replacements. No host Python or ICU installation is needed to execute an image.

`encodings.aliases.aliases` and the codec registry share a mutable dictionary. The data comes from CPython 3.13.5 `encodings.aliases` (PSF license). The dictionary records all 327 aliases in their original order. Only UTF-8, ASCII and Latin-1 have built-in encoder and decoder implementations here. Listing an alias does not enable its codec.

Regenerate from the SDK checkout with CPython 3.13.5 and clang-format 19.

```sh
python3 modules/python-codecs/tools/codec_aliases.py | "${XDG_CACHE_HOME:-$HOME/.cache}/ziran/format-tools/bin/clang-format" --style=file --assume-filename=modules/python-codecs/alias_data.h > "$TMPDIR/alias_data.h"
cmp "$TMPDIR/alias_data.h" modules/python-codecs/alias_data.h
```
