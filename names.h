enum { UTF8, ASCII, LATIN1 };

/* Collapse punctuation between words. Dots are part of package names. */
static Value normalize_name(Value input) {
  int bytes = py_is_bytes(input);
  if (!bytes && !zxv_is_string(input)) {
    py_throw("TypeError", "expected an encoding name");
  }
  Value result = zx_array();
  int separator = 0;
  for (int i = 0; i < zx_length(input); i++) {
    int c = bytes ? (int)zx_number(zx_get(input, i)) : (int)zx_char_code(input, i);
    if (bytes && c > 127) {
      py_throw("UnicodeDecodeError", "encoding name must be ASCII");
    }
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        c == '.') {
      if (separator && zx_length(result)) {
        zxv_append(result, zx("_"));
      }
      zxv_append(result, zxv_char(c));
      separator = 0;
    } else {
      separator = 1;
    }
  }
  return py_join(zx(""), result);
}

static int canonical_encoding(Value name) {
  return zx_equal(name, "utf_8")     ? UTF8
         : zx_equal(name, "ascii")   ? ASCII
         : zx_equal(name, "latin_1") ? LATIN1
                                     : -1;
}

/* The alias dictionary holds names even for codecs not linked into this
 * image. Its entries are data, not implementations of those codecs. */
static int encoding_kind(Value key, Value aliases) {
  Value target = zx_method(aliases, "get", key);
  if (!zx_truth(target)) {
    target = zx_method(aliases, "get", zxv_replace_all(key, zx("."), zx("_")));
  }
  int kind = canonical_encoding(target);
  return kind >= 0 ? kind : canonical_encoding(key);
}
