# Python codecs

The portable C99 adapters use `ziran/bytes` and `ziran/text` to decode and encode text. `encodings.utf_8` exposes the same functions and classes as the codec registry. Each `getregentry()` call constructs a distinct `CodecInfo`. The reference is CPython 3.13.5 `Lib/encodings/utf_8.py` and `Lib/codecs.py` (PSF license).

`namereplace` uses the CPython 3.13.5 character names from [ziran/python-string](../python-string/UNICODE.md). Unnamed characters take the hexadecimal escape specified by the Python error handler. It shares the backslash handler's escape formatter and the existing callback registry, including user replacements. No host Python or ICU installation is needed to execute an image.
