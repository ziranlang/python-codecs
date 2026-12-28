/* Codec error callbacks operate on byte indices when decoding and Unicode
 * character indices when encoding or translating, even on UTF-16 storage. */
#include "../python-string/py_names.h"

static Value error_handlers;

enum {
  STRICT,
  REPLACE,
  IGNORE,
  BACKSLASH,
  XML_REFERENCE,
  NAME_REFERENCE,
  SURROGATE_PASS
};

static Value handler_slot(Value name, int registering) {
  if (!zxv_is_string(name)) {
    py_throw_val(
        "TypeError",
        zx_join(registering ? "register_error() argument 1" : "lookup_error() argument",
                " must be str, not ",
                py_absent(name) ? zx("None") : py_type_name(name)));
  }
  for (int i = 0; i < zx_length(name); ++i) {
    if (!zx_char_code(name, i)) {
      py_throw("ValueError", "embedded null character");
    }
  }
  return zx_join("$", name);
}

static Value register_handler(Value unused, Value args) {
  (void)unused;
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (!py_absent(kw)) {
    py_throw("TypeError", "_codecs.register_error() takes no keyword arguments");
  }
  if (n != 2) {
    py_throw_val("TypeError",
                 zx_join("register_error expected 2 arguments, got ", py_digits(n)));
  }
  Value slot = handler_slot(zx_get(args, 0), 1), handler = zx_get(args, 1);
  if (!zx_equal(zxv_typeof(handler), "function")) {
    py_throw("TypeError", "handler must be callable");
  }
  zx_set(error_handlers, slot, handler);
  return zx_null();
}

static Value find_handler(Value name) {
  Value handler = zx_get(error_handlers, handler_slot(name, 0));
  if (py_absent(handler)) {
    py_throw_val("LookupError", zx_join("unknown error handler name '", name, "'"));
  }
  return handler;
}

static Value lookup_handler(Value unused, Value args) {
  (void)unused;
  return find_handler(positional_argument(args, "_codecs.lookup_error"));
}

static Value hex_escape(unsigned point) {
  char out[12];
  if (point < 256) {
    snprintf(out, sizeof out, "\\x%02x", point);
  } else if (point < 65536) {
    snprintf(out, sizeof out, "\\u%04x", point);
  } else {
    snprintf(out, sizeof out, "\\U%08x", point);
  }
  return zx(out);
}

static Value name_escape(unsigned point) {
  char name[96];
  if (py_character_name(point, name)) {
    return zx_join("\\N{", zx(name), "}");
  }
  return hex_escape(point);
}

static Value error_result(int mode, int decode, int encode, Value items, int start,
                          int end) {
  Value pieces = zx_array();
  if (mode == NAME_REFERENCE && end < start) {
    end = start;
  }
  if (mode == REPLACE && decode) {
    zxv_append(pieces, zx("�"));
  } else if (mode != IGNORE) {
    if (mode == REPLACE && end < start) {
      py_throw("SystemError", "Negative size passed to PyUnicode_New");
    }
    for (int i = start; i < end; i++) {
      if (mode == REPLACE) {
        zxv_append(pieces, encode ? zx("?") : zx("�"));
      } else {
        size_t at = 0;
        unsigned point = i < 0    ? 0
                         : decode ? (unsigned)byte_at(items, i)
                                  : py_string_point(zx_get(items, i), &at);
        zxv_append(pieces, mode == NAME_REFERENCE ? name_escape(point)
                           : mode == BACKSLASH    ? hex_escape(point)
                                               : zx_join("&#", py_digits(point), ";"));
      }
    }
  }
  return py_tuple_from_array(zx_list(py_join(zx(""), pieces), end));
}

/* The callback accepts UTF spellings with optional '-' or '_' separators.
 * It must reject general registry aliases, even aliases of UTF-8. Return the
 * encoded width, negated for big-endian code units. */
static int surrogate_width(Value name) {
  char key[10];
  int length = zx_length(name);
  if (length < 4 || length >= (int)sizeof key) {
    return 0;
  }
  for (int i = 0; i < length; i++) {
    unsigned c = zx_char_code(name, i);
    if (!c || c >= 128) {
      return 0;
    }
    key[i] = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
  }
  key[length] = 0;
  if (strncmp(key, "utf", 3)) {
    return 0;
  }
  const char *suffix = key + 3;
  if (*suffix == '-' || *suffix == '_') {
    suffix++;
  }
  if (!strcmp(suffix, "8")) {
    return 3;
  }
  int width = !strncmp(suffix, "16", 2) ? 2 : !strncmp(suffix, "32", 2) ? 4 : 0;
  if (!width) {
    return 0;
  }
  suffix += 2;
  if (!*suffix) {
    return width;
  }
  if (*suffix == '-' || *suffix == '_') {
    suffix++;
  }
  return !strcmp(suffix, "le") ? width : !strcmp(suffix, "be") ? -width : 0;
}

static Value surrogate_pass(Value error, int decode, Value items, int start, int end) {
  int format = surrogate_width(zx_get(error, "encoding"));
  int width = format < 0 ? -format : format;
  if (!width || start < 0) {
    zxv_throw(error);
  }
  if (decode) {
    /* The decoder reports the first bad byte. Inspect one entire code unit
     * past that position, even if the exception's span is only one byte. */
    if (start + width > zx_length(items)) {
      zxv_throw(error);
    }
    unsigned point = 0;
    if (width == 3) {
      unsigned second = byte_at(items, start + 1), third = byte_at(items, start + 2);
      if (byte_at(items, start) != 0xed || (second & 0xe0) != 0xa0 ||
          (third & 0xc0) != 0x80) {
        zxv_throw(error);
      }
      point = 0xd800 | ((second & 31) << 6) | (third & 63);
    } else {
      for (int i = 0; i < width; i++) {
        int offset = format < 0 ? width - 1 - i : i;
        point |= (unsigned)byte_at(items, start + offset) << (8 * i);
      }
    }
    if (point < 0xd800 || point > 0xdfff) {
      zxv_throw(error);
    }
    return py_tuple_from_array(zx_list(py_string_character(point), start + width));
  }
  Value bytes = zx_array();
  for (int i = start; i < end; i++) {
    size_t at = 0;
    unsigned point = py_string_point(zx_get(items, i), &at);
    if (point < 0xd800 || point > 0xdfff) {
      zxv_throw(error);
    }
    if (width == 3) {
      zxv_append(bytes, zx(0xed));
      zxv_append(bytes, zx(0x80 | ((point >> 6) & 63)));
      zxv_append(bytes, zx(0x80 | (point & 63)));
    } else {
      for (int j = 0; j < width; j++) {
        int shift = 8 * (format < 0 ? width - 1 - j : j);
        zxv_append(bytes, zx((point >> shift) & 255));
      }
    }
  }
  return py_tuple_from_array(zx_list(zxv_new_bytes(bytes), end));
}

static Value handle_error(Value policy, Value args) {
  const char *names[] = {"strict_errors",
                         "replace_errors",
                         "ignore_errors",
                         "backslashreplace_errors",
                         "xmlcharrefreplace_errors",
                         "namereplace_errors",
                         "surrogatepass"};
  Value error = positional_argument(args, names[(int)zx_number(policy)]);
  Value kind = py_absent(error) ? zx_undefined() : zx_get(error, "kind");
  int mode = zx_number(policy);
  if (mode == STRICT) {
    if (py_absent(kind)) {
      py_throw("TypeError", "codec must pass exception instance");
    }
    zxv_throw(error);
  }
  int decode = zx_equal(kind, "UnicodeDecodeError"),
      encode = zx_equal(kind, "UnicodeEncodeError");
  if (!encode && (mode == XML_REFERENCE || mode == NAME_REFERENCE ||
                  (!decode && (mode == SURROGATE_PASS ||
                               !zx_equal(kind, "UnicodeTranslateError"))))) {
    py_throw_val("TypeError", zx_join("don't know how to handle ",
                                      py_absent(kind) ? py_type_name(error) : kind,
                                      " in error callback"));
  }
  Value object = zx_get(error, "object");
  Value items = decode ? object : py_string_characters(object);
  int length = zx_length(items);
  double start = zx_number(zx_get(error, "start")),
         end = zx_number(zx_get(error, "end"));
  start = start < 0 ? 0 : start >= length ? length - 1 : start;
  end = end < 1 ? 1 : end;
  if (end > length) {
    end = length;
  }
  if (mode == SURROGATE_PASS) {
    return surrogate_pass(error, decode, items, start, end);
  }
  return error_result(mode, decode, encode, items, start, end);
}

static Value builtin_handler(const char *name, int mode) {
  Value handler = zxv_bind(handle_error, zx(mode));
  zx_set(handler, "__name__", zx_join(name, "_errors"));
  zx_set(error_handlers, handler_slot(zx(name), 1), handler);
  zx_set(error_handlers, mode, handler);
  return handler;
}

static Value coding_error(int decoding, int kind, Value object, size_t start,
                          size_t end, const char *reason) {
  Value types = zxv_import("ziran/python/exceptions.c", "types");
  Value type = zx_get(types, decoding ? "UnicodeDecodeError" : "UnicodeEncodeError");
  const char *name = kind == UTF8 ? "utf-8" : kind == ASCII ? "ascii" : "latin-1";
  return zx_call(type, name, object, start, end, reason);
}

/* A callback may return bytes directly on encode, or replacement text and a
 * new input position. Negative positions are relative to the end of the input. */
static Value recover(Value name, Value error, int decode, size_t length,
                     size_t *position) {
  Value pair = zxv_call1(find_handler(name), error);
  if (!zxv_is_array(pair) || !zx_truth(zx_get(pair, "$tuple")) ||
      zx_length(pair) != 2 ||
      (!zxv_is_string(zx_get(pair, 0)) && (decode || !py_is_bytes(zx_get(pair, 0))))) {
    py_throw("TypeError",
             decode ? "decoding error handler must return (str, int) tuple"
                    : "encoding error handler must return (str/bytes, int) tuple");
  }
  Value index = zx_get(pair, 1);
  if (!py_absent(index) &&
      zx_equal(zxv_typeof(zx_get(index, "__index__")), "function")) {
    index = zx_method(index, "__index__");
  }
  if (!py_is_real(index) || py_is_float(index)) {
    py_throw_val("TypeError", zx_join("'", py_type_name(index),
                                      "' object cannot be interpreted as an integer"));
  }
  double next = zx_number(index);
  if (next < 0) {
    next += length;
  }
  if (next < 0 || next > length) {
    py_throw_val("IndexError", zx_join("position ", py_digits(next),
                                       " from error handler out of bounds"));
  }
  *position = (size_t)next;
  return zx_get(pair, 0);
}

static int encodable(int kind, unsigned point) {
  return kind == ASCII    ? point < 128
         : kind == LATIN1 ? point < 256
                          : (point < 0xd800 || point > 0xdfff);
}

static void emit_point(Value out, int kind, unsigned point) {
  if (kind != UTF8 || point < 128) {
    zxv_append(out, zx(point));
    return;
  }
  unsigned char bytes[4];
  size_t width = zx_text_utf8_sequence(point, bytes);
  for (size_t i = 0; i < width; i++) {
    zxv_append(out, zx(bytes[i]));
  }
}

static unsigned item_point(Value items, size_t index) {
  size_t at = 0;
  return py_string_point(zx_get(items, index), &at);
}

/* Use character indexing only on the error path. Adjacent unencodable
 * characters form one exception, so a handler can consume the whole span. */
static Value encode_with_handler(Value input, int kind, Value name) {
  Value items = py_string_characters(input), out = zx_array();
  size_t length = zx_length(items), at = 0;
  while (at < length) {
    unsigned point = item_point(items, at);
    if (encodable(kind, point)) {
      emit_point(out, kind, point);
      at++;
      continue;
    }
    if (zx_equal(name, "surrogateescape") && point >= 0xdc80 && point <= 0xdcff) {
      zxv_append(out, zx(point - 0xdc00));
      at++;
      continue;
    }
    size_t end = at + 1;
    while (end < length && !encodable(kind, item_point(items, end))) {
      end++;
    }
    /* Avoid re-indexing the entire input at every alternating error. */
    int mode = zx_equal(name, "xmlcharrefreplace")  ? XML_REFERENCE
               : zx_equal(name, "namereplace")      ? NAME_REFERENCE
               : zx_equal(name, "backslashreplace") ? BACKSLASH
                                                    : -1;
    if (mode >= 0 && zx_equal(find_handler(name), zx_get(error_handlers, mode))) {
      Value result = error_result(mode, 0, 1, items, at, end);
      Value replacement = zx_get(result, 0);
      for (int i = 0; i < zx_length(replacement); i++) {
        zxv_append(out, zx(zx_char_code(replacement, i)));
      }
      at = end;
      continue;
    }
    const char *reason = kind == UTF8    ? "surrogates not allowed"
                         : kind == ASCII ? "ordinal not in range(128)"
                                         : "ordinal not in range(256)";
    Value error = coding_error(0, kind, input, at, end, reason);
    if (zx_equal(name, zx_undefined()) || zx_equal(name, "strict") ||
        zx_equal(name, "surrogateescape")) {
      zxv_throw(error);
    }
    Value text = recover(name, error, 0, length, &at);
    if (py_is_bytes(text)) {
      for (int i = 0; i < zx_length(text); i++) {
        zxv_append(out, zx_get(text, i));
      }
    } else {
      for (size_t i = 0; i < zx_length(text);) {
        unsigned cp = py_string_point(text, &i);
        if (!encodable(kind, cp)) {
          zxv_throw(error);
        }
        emit_point(out, kind, cp);
      }
    }
  }
  return py_tuple_from_array(zx_list(zxv_new_bytes(out), length));
}
