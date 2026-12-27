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

static int encoding_kind(Value key) {
  static const char *const aliases[][16] = {
      {"utf_8", "utf8", "utf", "u8", "utf8_ucs2", "utf8_ucs4", "cp65001"},
      {"ascii", "us_ascii", "646", "ansi_x3.4_1968", "ansi_x3_4_1968", "ansi_x3.4_1986",
       "cp367", "csascii", "ibm367", "iso646_us", "iso_646.irv_1991", "iso_ir_6", "us"},
      {"latin_1", "latin1", "iso8859_1", "iso_8859_1", "l1", "8859", "cp819",
       "csisolatin1", "ibm819", "iso8859", "iso_8859_1_1987", "iso_ir_100", "latin"}};
  for (int kind = UTF8; kind <= LATIN1; kind++) {
    for (int i = 0; aliases[kind][i]; i++) {
      if (zx_equal(key, aliases[kind][i])) {
        return kind;
      }
    }
  }
  return -1;
}
