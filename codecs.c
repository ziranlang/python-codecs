#include "../python/py_common.h"
#include "../python/py_case.h"
#include "../python/py_text.h"
#include "../bytes/encoding.h"
#include <zx.h>

enum { UTF8, ASCII, LATIN1 };

static int encoding(Value name) {
  if (zx_equal(name, zx_undefined())) {
    return UTF8;
  }
  if (!zxv_is_string(name)) {
    py_throw("TypeError", "encoding must be a string");
  }
  Value normalized = zxv_call1(zxv_import("./encodings.c", "normalize_encoding"), name);
  Value key = py_lower(normalized);
  if (zx_equal(key, "utf_8") || zx_equal(key, "utf8") || zx_equal(key, "utf") ||
      zx_equal(key, "u8")) {
    return UTF8;
  }
  if (zx_equal(key, "ascii") || zx_equal(key, "us_ascii") || zx_equal(key, "646")) {
    return ASCII;
  }
  if (zx_equal(key, "latin_1") || zx_equal(key, "latin1") ||
      zx_equal(key, "iso8859_1") || zx_equal(key, "iso_8859_1") ||
      zx_equal(key, "l1")) {
    return LATIN1;
  }
  py_throw_val("LookupError", zx_join("unknown encoding: ", name));
  return -1;
}

static int policy(Value errors) {
  if (zx_equal(errors, zx_undefined()) || zx_equal(errors, "strict")) {
    return 0;
  }
  if (zx_equal(errors, "replace")) {
    return 1;
  }
  if (zx_equal(errors, "ignore")) {
    return 2;
  }
  py_throw("LookupError", "unsupported error handler");
  return -1;
}

/* The repr of the character a codec refused, as a UnicodeEncodeError shows it. */
static Value char_repr(Value input, double start, double count) {
  double at = start;
  unsigned cp = code_point(input, &at, start + count);
  Value body;
  char buffer[16];
  int printable = cp >= 0x20 && cp < 0x7f;
  if (printable) {
    body = zxv_units(input, start, count);
  } else if (cp < 0x100) {
    snprintf(buffer, sizeof buffer, "\\x%02x", cp);
    body = zx(buffer);
  } else if (cp < 0x10000) {
    snprintf(buffer, sizeof buffer, "\\u%04x", cp);
    body = zx(buffer);
  } else {
    snprintf(buffer, sizeof buffer, "\\U%08x", cp);
    body = zx(buffer);
  }
  return zx_join("'", body, "'");
}

static Value encode_pair(Value codec, Value args) {
  Value input = zx_get(args, 0);
  if (!zxv_is_string(input)) {
    py_throw("TypeError", "expected a string");
  }
  int xml = zx_equal(zx_get(args, 1), "xmlcharrefreplace");
  int kind = (int)zx_number(codec), errors = xml ? 1 : policy(zx_get(args, 1));
  Value output = zx_array();
  int count = 0;
  for (double i = 0; i < zx_length(input); i++) {
    double start = i;
    unsigned cp = code_point(input, &i, zx_length(input));
    count++;
    int bad = (kind == ASCII && cp > 127) || (kind == LATIN1 && cp > 255) ||
              (cp == 0xfffd && zx_char_code(input, start) != 0xfffd);
    if (bad) {
      if (xml) {
        unsigned scalar = cp == 0xfffd ? (unsigned)zx_char_code(input, start) : cp;
        Value reference = zx_join("&#", py_digits(scalar), ";");
        if (kind == UTF8) {
          zxv_append(output, reference);
        } else {
          for (int j = 0; j < zx_length(reference); j++) {
            zxv_append(output, zx(zx_char_code(reference, j)));
          }
        }
        continue;
      }
      if (!errors) {
        py_throw_val(
            "UnicodeEncodeError",
            kind == UTF8
                ? zx_join("'utf-8' codec can't encode character ",
                          char_repr(input, start, i + 1 - start), " in position ",
                          zxv_to_string(zx((double)count - 1)),
                          ": surrogates not allowed")
                : zx_join("'", kind == ASCII ? "ascii" : "latin-1",
                          "' codec can't encode character ",
                          char_repr(input, start, i + 1 - start), " in position ",
                          zxv_to_string(zx((double)count - 1)),
                          kind == ASCII ? ": ordinal not in range(128)"
                                        : ": ordinal not in range(256)"));
      }
      if (errors == 2) {
        continue;
      }
      cp = '?';
    }
    if (kind != UTF8) {
      zxv_append(output, zx(cp));
    } else if (errors) {
      zxv_append(output, bad ? zx("?") : zxv_units(input, start, i + 1 - start));
    }
  }
  Value bytes = kind == UTF8 ? utf8_bytes(errors ? py_join(zx(""), output) : input)
                             : zxv_new_bytes(output);
  return py_tuple_from_array(zx_list(bytes, count));
}

static Value utf8_result(Value request, Value ignored) {
  (void)ignored;
  Value data = zx_get(request, 0), pending = zx_undefined();
  Value result =
      read_utf8(data, 0, zx_length(data), &pending, !zx_truth(zx_get(request, 1)),
                (int)zx_number(zx_get(request, 2)));
  double used = zx_length(data) - (py_absent(pending) ? 0 : zx_length(pending));
  return py_tuple_from_array(zx_list(result, used));
}

static Value decode_pair(Value codec, Value args) {
  Value data = py_contiguous_bytes(zx_get(args, 0));
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "expected bytes-like input");
  }
  int kind = (int)zx_number(codec), errors = policy(zx_get(args, 1));
  if (kind == UTF8) {
    Value request = zx_list(data, zx_get(args, 2), zx(errors == 2 ? 2 : !errors));
    Value result = zxv_protect(zxv_bind(utf8_result, request));
    if (!zx_truth(zx_get(result, 0))) {
      Value error = zx_get(result, 1);
      if (zx_equal(zx_get(error, "code"), "ERR_ENCODING_INVALID_ENCODED_DATA")) {
        py_throw("UnicodeDecodeError", "invalid UTF-8 sequence");
      }
      zxv_throw(error);
    }
    return zx_get(result, 1);
  }
  double invalid;
  Value result = zx_bytes_decode_single(data, kind == ASCII, errors, &invalid);
  if (invalid >= 0) {
    py_throw("UnicodeDecodeError", "byte outside ASCII range");
  }
  return py_tuple_from_array(zx_list(result, zx_length(data)));
}

static Value convert(Value decoding, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value input = py_require_arg(args, n, 0, kw, "obj");
  Value codec = zx(encoding(py_arg(args, n, 1, kw, "encoding", zx_undefined())));
  Value errors = py_arg(args, n, 2, kw, "errors", zx("strict"));
  Value pair = zx_truth(decoding)
                   ? decode_pair(codec, zx_list(input, errors, zx_bool(1)))
                   : encode_pair(codec, zx_list(input, errors));
  return zx_get(pair, 0);
}

static void zx_module_init(void) {
  zxv_export("encode", zxv_bind(convert, zx_bool(0)));
  zxv_export("decode", zxv_bind(convert, zx_bool(1)));
  zxv_export("utf_8_encode", zxv_bind(encode_pair, zx(UTF8)));
  zxv_export("utf_8_decode", zxv_bind(decode_pair, zx(UTF8)));
  zxv_export("ascii_encode", zxv_bind(encode_pair, zx(ASCII)));
  zxv_export("ascii_decode", zxv_bind(decode_pair, zx(ASCII)));
  zxv_export("latin_1_encode", zxv_bind(encode_pair, zx(LATIN1)));
  zxv_export("latin_1_decode", zxv_bind(decode_pair, zx(LATIN1)));
}
