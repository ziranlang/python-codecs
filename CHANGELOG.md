# Changelog

## [Unreleased]
- Encode XML character references directly into the output bytes.

- UTF-8 preserves lone surrogates when `surrogatepass` is requested.

- StreamReader honors charbuffertype when reading, seeking and resetting text or binary streams.
- The namereplace error handler emits Unicode character names and hexadecimal escapes for unnamed characters.
- encodings.utf_8 shares the registry’s UTF-8 codec functions and stream classes.
- Updating the Python encoding alias dictionary affects new codec lookups.
