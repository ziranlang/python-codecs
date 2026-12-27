#include "../python/py_common.h"
#include "../python/py_case.h"
#include "../python/py_text.h"
#include "../bytes/encoding.h"
#include <zx.h>

extern Value BOM_UTF8;
extern Value BOM_UTF16_BE;
extern Value BOM_UTF16_LE;
extern Value BOM_UTF16;
extern Value BOM_UTF32_BE;
extern Value BOM_UTF32_LE;
extern Value BOM_UTF32;
extern Value BOM;
extern Value BOM_BE;
extern Value BOM_LE;
extern Value BOM32_BE;
extern Value BOM32_LE;
extern Value BOM64_BE;
extern Value BOM64_LE;
extern Value Codec;
extern Value StreamReader;
extern Value StreamWriter;
extern Value StreamReaderWriter;
extern Value StreamRecoder;
extern Value getreader(const char *encoding);
extern Value getwriter(const char *encoding);
// clang-format off
extern Value EncodedFile(Value file, const char *data_encoding,
    ZX_OPTIONAL const char *file_encoding,
    ZX_OPTIONAL const char *errors);
// clang-format on
extern Value IncrementalEncoder;
extern Value IncrementalDecoder;
extern Value getincrementalencoder(const char *encoding);
extern Value getincrementaldecoder(const char *encoding);
extern Value getencoder(const char *encoding);
extern Value getdecoder(const char *encoding);
/* ZX source annotations apply to the entire parameter line. */
// clang-format off
extern Value encode(Value obj,
    ZX_OPTIONAL const char *encoding,
    ZX_OPTIONAL const char *errors);
extern Value decode(Value obj,
    ZX_OPTIONAL const char *encoding,
    ZX_OPTIONAL const char *errors);
extern Value utf_8_encode(const char *input,
    ZX_OPTIONAL const char *errors);
extern Value utf_8_decode(Value input,
    ZX_OPTIONAL const char *errors,
    ZX_OPTIONAL _Bool final);
extern Value ascii_encode(const char *input,
    ZX_OPTIONAL const char *errors);
extern Value ascii_decode(Value input,
    ZX_OPTIONAL const char *errors);
extern Value latin_1_encode(const char *input,
    ZX_OPTIONAL const char *errors);
extern Value latin_1_decode(Value input,
    ZX_OPTIONAL const char *errors);
// clang-format on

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
  if (cp == 0xfffd) {
    cp = (unsigned)zx_char_code(input, start);
  }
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
  Value handler = zx_get(args, 1);
  int xml = zx_equal(handler, "xmlcharrefreplace");
  int escape = zx_equal(handler, "surrogateescape");
  int kind = (int)zx_number(codec), errors = xml ? 1 : escape ? 0 : policy(handler);
  Value output = zx_array();
  int count = 0;
  for (double i = 0; i < zx_length(input); i++) {
    double start = i;
    unsigned cp = code_point(input, &i, zx_length(input));
    count++;
    int bad = (kind == ASCII && cp > 127) || (kind == LATIN1 && cp > 255) ||
              (cp == 0xfffd && zx_char_code(input, start) != 0xfffd);
    if (bad) {
      /* Only lone low surrogates in this range represent escaped bytes.
       * A low unit in a valid supplementary character is part of its scalar. */
      unsigned unit = (unsigned)zx_char_code(input, start);
      if (escape && unit >= 0xdc80 && unit <= 0xdcff) {
        zxv_append(output, zx(unit - 0xdc00));
        continue;
      }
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
    } else if (escape) {
      unsigned char encoded[4];
      size_t width = zx_text_utf8_sequence(cp, encoded);
      for (size_t j = 0; j < width; j++) {
        zxv_append(output, zx(encoded[j]));
      }
    } else if (errors) {
      zxv_append(output, bad ? zx("?") : zxv_units(input, start, i + 1 - start));
    }
  }
  Value bytes = kind == UTF8 && !escape
                    ? utf8_bytes(errors ? py_join(zx(""), output) : input)
                    : zxv_new_bytes(output);
  return py_tuple_from_array(zx_list(bytes, count));
}

static Value utf8_result(Value request, Value ignored) {
  (void)ignored;
  Value data = zx_get(request, 0), pending = zx_undefined();
  double end = zx_length(data);
  int stream = !zx_truth(zx_get(request, 1));
  /* CPython defers a possible surrogate until it sees the third byte. End
   * the preceding input at this known lead byte, even for an invalid prefix. */
  if (stream && end >= 2 && byte_at(data, end - 2) == 0xed &&
      byte_at(data, end - 1) >= 0xa0 && byte_at(data, end - 1) <= 0xbf) {
    end -= 2;
    stream = 0;
  }
  Value result =
      read_utf8(data, 0, end, &pending, stream, (int)zx_number(zx_get(request, 2)));
  double used = end - (py_absent(pending) ? 0 : zx_length(pending));
  return py_tuple_from_array(zx_list(result, used));
}

/* surrogateescape preserves each undecodable high byte as U+DC80..U+DCFF.
 * Leave an incomplete UTF-8 prefix for the incremental decoder's next chunk. */
static Value decode_escaped(Value data, int utf8, int final) {
  Text out = {zx_array(), zx(""), 0};
  size_t at = 0, length = (size_t)zx_length(data);
  while (at < length) {
    unsigned first = (unsigned)byte_at(data, at);
    if (first < 128) {
      append(&out, first);
      at++;
      continue;
    }
    if (utf8) {
      unsigned char bytes[4];
      bytes[0] = (unsigned char)first;
      size_t size = 1, width = 1 + zx_text_continuation_count(first);
      while (size < width && at + size < length) {
        bytes[size] = (unsigned char)byte_at(data, at + size);
        size++;
      }
      size_t used = 0;
      unsigned scalar;
      ZxTextStatus status = zx_text_utf8_next(bytes, size, &used, &scalar);
      if (status == ZX_TEXT_OK) {
        append_code(&out, scalar);
        at += used;
        continue;
      }
      /* CPython defers an ED A0..BF prefix until the third byte, even
       * though it cannot form a Unicode scalar. */
      int split_surrogate =
          first == 0xed && size == 2 && bytes[1] >= 0xa0 && bytes[1] <= 0xbf;
      if (!final && (status == ZX_TEXT_SPLIT || split_surrogate)) {
        break;
      }
    }
    append(&out, 0xdc00 + first);
    at++;
  }
  return py_tuple_from_array(zx_list(joined(&out), at));
}

/* The shared decoder reports failure without Python exception state. Locate
 * the first invalid scalar only on that path, including valid prefix bytes
 * in the error span and leaving the next start byte for the next operation. */
static void decoding_error(Value data, const char *name, size_t start, size_t end,
                           const char *reason) {
  Value type =
      zx_get(zxv_import("ziran/python/exceptions.c", "types"), "UnicodeDecodeError");
  zxv_throw(zx_call(type, name, data, start, end, reason));
}

static void utf8_error(Value data) {
  size_t size, at = 0;
  uint8_t *bytes = py_bytes_data(data, &size);
  while (at < size) {
    unsigned cp;
    ZxTextStatus status = zx_text_utf8_next(bytes, size, &at, &cp);
    if (status == ZX_TEXT_OK) {
      continue;
    }
    unsigned lead = bytes[at];
    size_t end = at + 1;
    unsigned width = zx_text_continuation_count(lead);
    unsigned lo = zx_text_second_low(lead), hi = zx_text_second_high(lead);
    while (end < size && end <= at + width && bytes[end] >= lo && bytes[end] <= hi) {
      end++;
      lo = 0x80;
      hi = 0xbf;
    }
    free(bytes);
    decoding_error(data, "utf-8", at, end,
                   !width                    ? "invalid start byte"
                   : status == ZX_TEXT_SPLIT ? "unexpected end of data"
                                             : "invalid continuation byte");
    return;
  }
  free(bytes);
}

static Value decode_pair(Value codec, Value args) {
  Value data = py_contiguous_bytes(zx_get(args, 0));
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "expected bytes-like input");
  }
  int kind = (int)zx_number(codec);
  int escape = zx_equal(zx_get(args, 1), "surrogateescape");
  if (escape && kind != LATIN1) {
    return decode_escaped(data, kind == UTF8, zx_truth(zx_get(args, 2)));
  }
  int errors = escape ? 0 : policy(zx_get(args, 1));
  if (kind == UTF8) {
    Value request = zx_list(data, zx_get(args, 2), zx(errors == 2 ? 2 : !errors));
    Value result = zxv_protect(zxv_bind(utf8_result, request));
    if (!zx_truth(zx_get(result, 0))) {
      Value error = zx_get(result, 1);
      if (zx_equal(zx_get(error, "code"), "ERR_ENCODING_INVALID_ENCODED_DATA")) {
        utf8_error(data);
      }
      zxv_throw(error);
    }
    return zx_get(result, 1);
  }
  double invalid;
  Value result = zx_bytes_decode_single(data, kind == ASCII, errors, &invalid);
  if (invalid >= 0) {
    decoding_error(data, "ascii", invalid, invalid + 1, "ordinal not in range(128)");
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

/* The UTF-8 registry decoder consumes a complete input. The low-level
 * utf_8_decode also supports an incomplete final multibyte sequence. */
static Value complete_utf8(Value codec, Value args) {
  const char *const names[] = {"input", "errors"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, n, names, 2);
  if (n > 2) {
    py_throw_val("TypeError",
                 zx_join("decode() takes from 1 to 2 positional arguments but ",
                         py_digits(n), " were given"));
  }
  Value input = py_arg(args, n, 0, kw, "input", zx_undefined());
  if (zx_equal(input, zx_undefined())) {
    py_throw("TypeError", "decode() missing 1 required positional argument: 'input'");
  }
  Value errors = py_arg(args, n, 1, kw, "errors", zx("strict"));
  return decode_pair(codec, zx_list(input, errors, zx_bool(1)));
}

static Value lookup_function(Value table, Value args) {
  const char *const names[] = {"encoding"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, n, names, 1);
  Value key = py_arg(args, n, 0, kw, "encoding", zx_undefined());
  if (zx_equal(key, zx_undefined())) {
    py_throw_val("TypeError",
                 zx_join(zx_get(table, 3),
                         "() missing 1 required positional argument: 'encoding'"));
  }
  if (n > 1) {
    py_throw_val("TypeError",
                 zx_join(zx_get(table, 3), "() takes 1 positional argument but ",
                         py_digits(n), " were given"));
  }
  if (!zxv_is_string(key)) {
    py_throw_val("TypeError",
                 zx_join("lookup() argument must be str, not ", py_type_name(key)));
  }
  return zx_get(table, encoding(key));
}

static void incremental_arity(Value self, const char *name, size_t count, int minimum,
                              int maximum) {
  if (count <= maximum) {
    return;
  }
  Value message =
      minimum == maximum
          ? zx_join("takes ", py_digits(minimum + 1),
                    minimum ? " positional arguments" : " positional argument")
          : zx_join("takes from ", py_digits(minimum + 1), " to ",
                    py_digits(maximum + 1), " positional arguments");
  py_throw_val("TypeError", zx_join(zx_get(self, "$owner"), ".", name, "() ", message,
                                    " but ", py_digits(count + 1), " were given"));
}

static Value incremental_input(Value self, const char *method, const char *name,
                               Value args, size_t n, Value kw) {
  Value input = py_arg(args, n, 0, kw, name, zx_undefined());
  if (zx_equal(input, zx_undefined())) {
    py_throw_val("TypeError",
                 zx_join(zx_get(self, "$owner"), ".", method,
                         "() missing 1 required positional argument: '", name, "'"));
  }
  return input;
}

/* A UTF-8 decoder owns the unconsumed suffix of its last successful call.
 * Stateless encoders and single-byte decoders have no buffered input. */
static Value incremental_getstate(Value self, Value args) {
  incremental_arity(self, "getstate", zx_length(args), 0, 0);
  if (!zx_truth(zx_get(self, "$decode"))) {
    return zx(0);
  }
  return py_tuple_from_array(zx_list(zx_get(self, "$pending"), 0));
}

static Value incremental_setstate(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  incremental_arity(self, "setstate", n, 1, 1);
  Value state = incremental_input(self, "setstate", "state", args, n, kw);
  if (zx_truth(zx_get(self, "$buffered"))) {
    zx_set(self, "$pending", zx_get(state, 0));
  }
  return zx_null();
}

static Value incremental_reset(Value self, Value args) {
  incremental_arity(self, "reset", zx_length(args), 0, 0);
  if (zx_truth(zx_get(self, "$buffered"))) {
    zx_set(self, "$pending", zxv_new_bytes(zx(0)));
  }
  return zx_null();
}

static Value incremental_convert(Value self, Value args) {
  const char *const names[] = {"input", "final"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, n, names, 2);
  const char *method = zx_truth(zx_get(self, "$decode")) ? "decode" : "encode";
  incremental_arity(self, method, n, 1, 2);
  Value input = incremental_input(self, method, "input", args, n, kw);
  Value final = py_arg(args, n, 1, kw, "final", zx_bool(0));
  Value errors = zx_get(self, "errors"), codec = zx_get(self, "$codec");
  if (zx_number(codec) < 0) {
    py_throw("NotImplementedError", "");
  }
  if (!zx_truth(zx_get(self, "$decode"))) {
    return zx_get(encode_pair(codec, zx_list(input, errors)), 0);
  }
  Value data = py_contiguous_bytes(input), pending = zx_get(self, "$pending");
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "expected bytes-like input");
  }
  if (zx_length(pending)) {
    Value joined = py_to_array(pending);
    for (int i = 0; i < zx_length(data); i++) {
      zxv_append(joined, zx_get(data, i));
    }
    data = zxv_new_bytes(joined);
  }
  Value pair = decode_pair(codec, zx_list(data, errors, final));
  if (zx_truth(zx_get(self, "$buffered"))) {
    double used = zx_number(zx_get(pair, 1));
    Value tail = zx_array();
    for (double i = used; i < zx_length(data); i++) {
      zxv_append(tail, zx_get(data, i));
    }
    zx_set(self, "$pending", zxv_new_bytes(tail));
  }
  return zx_get(pair, 0);
}

static Value incremental_new(Value context, Value args) {
  const char *const names[] = {"errors"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, n, names, 1);
  Value errors = py_arg(args, n, 0, kw, "errors", zx("strict"));
  Value codec = zx_get(context, 0), decoding = zx_get(context, 1);
  Value self = zx_props("$type", zx_get(context, 2), "$codec", codec, "$decode",
                        decoding, "errors", errors);
  zx_set(self, "$buffered", zx_bool(zx_truth(decoding) && zx_number(codec) == UTF8));
  zx_set(self, "$owner",
         zx_truth(zx_get(self, "$buffered")) ? "BufferedIncrementalDecoder"
         : zx_truth(decoding)                ? "IncrementalDecoder"
                                             : "IncrementalEncoder");
  incremental_arity(self, "__init__", n, 0, 1);
  zx_set(self, "$pending", zxv_new_bytes(zx(0)));
  zx_set(self, zx_truth(decoding) ? "decode" : "encode",
         zxv_bind(incremental_convert, self));
  zx_set(self, "reset", zxv_bind(incremental_reset, self));
  zx_set(self, "getstate", zxv_bind(incremental_getstate, self));
  zx_set(self, "setstate", zxv_bind(incremental_setstate, self));
  return self;
}

static Value incremental_type(int kind, int decoding, Value base) {
  Value context = zx_list(kind, zx_bool(decoding));
  Value type = zxv_bind(incremental_new, context);
  zx_set(context, 2, type);
  zx_set(type, "__name__", decoding ? "IncrementalDecoder" : "IncrementalEncoder");
  const char *module = kind == UTF8     ? "encodings.utf_8"
                       : kind == ASCII  ? "encodings.ascii"
                       : kind == LATIN1 ? "encodings.latin_1"
                                        : "codecs";
  zx_set(type, "__module__", module);
  if (!py_absent(base)) {
    zx_set(type, "__base__", base);
  }
  return type;
}

static Value incremental_table(int decoding, Value base) {
  return zx_list(incremental_type(UTF8, decoding, base),
                 incremental_type(ASCII, decoding, base),
                 incremental_type(LATIN1, decoding, base),
                 decoding ? "getincrementaldecoder" : "getincrementalencoder");
}

#include "streams.h"

static void zx_module_init(void) {
  zxv_declared_public();
  /* ZX uses little-endian byte order. The legacy names share the same bytes. */
  Value be16 = zxv_new_bytes(zx_list(0xfe, 0xff));
  Value le16 = zxv_new_bytes(zx_list(0xff, 0xfe));
  Value be32 = zxv_new_bytes(zx_list(0, 0, 0xfe, 0xff));
  Value le32 = zxv_new_bytes(zx_list(0xff, 0xfe, 0, 0));
  zxv_export("BOM_UTF8", zxv_new_bytes(zx_list(0xef, 0xbb, 0xbf)));
  zxv_export("BOM_UTF16_BE", be16);
  zxv_export("BOM_UTF16_LE", le16);
  zxv_export("BOM_UTF16", le16);
  zxv_export("BOM_UTF32_BE", be32);
  zxv_export("BOM_UTF32_LE", le32);
  zxv_export("BOM_UTF32", le32);
  zxv_export("BOM", le16);
  zxv_export("BOM_BE", be16);
  zxv_export("BOM_LE", le16);
  zxv_export("BOM32_BE", be16);
  zxv_export("BOM32_LE", le16);
  zxv_export("BOM64_BE", be32);
  zxv_export("BOM64_LE", le32);

  Value encoder_base = incremental_type(-1, 0, zx_null());
  Value decoder_base = incremental_type(-1, 1, zx_null());
  zxv_export("IncrementalEncoder", encoder_base);
  zxv_export("IncrementalDecoder", decoder_base);
  zxv_export("getincrementalencoder",
             zxv_bind(lookup_function, incremental_table(0, encoder_base)));
  zxv_export("getincrementaldecoder",
             zxv_bind(lookup_function, incremental_table(1, decoder_base)));

  Value utf8 = zxv_bind(encode_pair, zx(UTF8));
  Value ascii = zxv_bind(encode_pair, zx(ASCII));
  Value latin1 = zxv_bind(encode_pair, zx(LATIN1));
  Value read_ascii = zxv_bind(decode_pair, zx(ASCII));
  Value read_latin1 = zxv_bind(decode_pair, zx(LATIN1));
  zxv_export("encode", zxv_bind(convert, zx_bool(0)));
  zxv_export("decode", zxv_bind(convert, zx_bool(1)));
  zxv_export("utf_8_encode", utf8);
  zxv_export("utf_8_decode", zxv_bind(decode_pair, zx(UTF8)));
  zxv_export("ascii_encode", ascii);
  zxv_export("ascii_decode", read_ascii);
  zxv_export("latin_1_encode", latin1);
  zxv_export("latin_1_decode", read_latin1);
  Value encoders = zx_list(utf8, ascii, latin1, "getencoder");
  Value decoders =
      zx_list(zxv_bind(complete_utf8, zx(UTF8)), read_ascii, read_latin1, "getdecoder");
  zxv_export("getencoder", zxv_bind(lookup_function, encoders));
  zxv_export("getdecoder", zxv_bind(lookup_function, decoders));
  Value codec = stream_type(CODEC, -1, zx_null());
  Value reader = stream_type(READER, -1, codec),
        writer = stream_type(WRITER, -1, codec);
  Value readers = stream_table(READER, reader), writers = stream_table(WRITER, writer);
  Value recoder = stream_type(RECODER, -1, zx_null());
  zxv_export("Codec", codec);
  zxv_export("StreamReader", reader);
  zxv_export("StreamWriter", writer);
  zxv_export("StreamReaderWriter", stream_type(DUPLEX, -1, zx_null()));
  zxv_export("StreamRecoder", recoder);
  zxv_export("getreader", zxv_bind(lookup_function, readers));
  zxv_export("getwriter", zxv_bind(lookup_function, writers));
  zxv_export("EncodedFile", zxv_bind(encoded_file, zx_list(recoder, encoders, decoders,
                                                           readers, writers)));
}
