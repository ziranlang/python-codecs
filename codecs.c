#include "../python/py_common.h"
#include "../bytes/utf8.h"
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
  Value key = zx_method(normalized, "toLowerCase");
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

static Value encode_pair(Value codec, Value args) {
  Value input = zx_get(args, 0);
  if (!zxv_is_string(input)) {
    py_throw("TypeError", "expected a string");
  }
  int kind = (int)zx_number(codec), errors = policy(zx_get(args, 1));
  Value output = zx_array();
  int count = 0;
  for (double i = 0; i < zx_length(input); i++) {
    double start = i;
    unsigned cp = code_point(input, &i, zx_length(input));
    count++;
    int bad = (kind == ASCII && cp > 127) || (kind == LATIN1 && cp > 255) ||
              (cp == 0xfffd && zx_char_code(input, start) != 0xfffd);
    if (bad) {
      if (!errors) {
        py_throw("UnicodeEncodeError", "character cannot be encoded");
      }
      if (errors == 2) {
        continue;
      }
      cp = '?';
    }
    if (kind != UTF8) {
      zx_method(output, "push", cp);
    } else if (errors) {
      zx_method(output, "push",
                bad ? zx("?") : zx_method(input, "slice", start, i + 1));
    }
  }
  Value bytes = kind == UTF8
                    ? utf8_bytes(errors ? zx_method(output, "join", "") : input)
                    : zxv_new_bytes(output);
  return py_tuple_from_array(zx_list(bytes, count));
}

static Value utf8_result(Value request, Value ignored) {
  (void)ignored;
  Value data = zx_get(request, 0), pending = zx_undefined();
  Value result = read_utf8(data, 0, zx_length(data), &pending,
                           !zx_truth(zx_get(request, 1)), zx_truth(zx_get(request, 2)));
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
    if (errors == 2) {
      py_throw("LookupError", "UTF-8 ignore is unsupported");
    }
    Value request = zx_list(data, zx_get(args, 2), !errors);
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
  Text out = {zx_array(), zx(""), 0};
  for (int i = 0; i < zx_length(data); i++) {
    unsigned byte = (unsigned)byte_at(data, i);
    if (kind == ASCII && byte > 127) {
      if (!errors) {
        py_throw("UnicodeDecodeError", "byte outside ASCII range");
      }
      if (errors == 2) {
        continue;
      }
      byte = 0xfffd;
    }
    append(&out, byte);
  }
  return py_tuple_from_array(zx_list(joined(&out), zx_length(data)));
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
  zxv_export("encode", zxv_bind(convert, zx_bool(0)),
             "(obj: string, encoding?: string, errors?: string) => Uint8Array");
  zxv_export("decode", zxv_bind(convert, zx_bool(1)),
             "(obj: Uint8Array, encoding?: string, errors?: string) => string");
  zxv_export("utf_8_encode", zxv_bind(encode_pair, zx(UTF8)),
             "(value: string, errors?: string) => [Uint8Array, number]");
  zxv_export(
      "utf_8_decode", zxv_bind(decode_pair, zx(UTF8)),
      "(value: Uint8Array, errors?: string, final?: boolean) => [string, number]");
  zxv_export("ascii_encode", zxv_bind(encode_pair, zx(ASCII)),
             "(value: string, errors?: string) => [Uint8Array, number]");
  zxv_export("ascii_decode", zxv_bind(decode_pair, zx(ASCII)),
             "(value: Uint8Array, errors?: string) => [string, number]");
  zxv_export("latin_1_encode", zxv_bind(encode_pair, zx(LATIN1)),
             "(value: string, errors?: string) => [Uint8Array, number]");
  zxv_export("latin_1_decode", zxv_bind(decode_pair, zx(LATIN1)),
             "(value: Uint8Array, errors?: string) => [string, number]");
}
