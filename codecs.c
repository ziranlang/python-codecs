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
extern Value strict_errors(Value exception);
extern Value ignore_errors(Value exception);
extern Value replace_errors(Value exception);
extern Value backslashreplace_errors(Value exception);
extern Value xmlcharrefreplace_errors(Value exception);
extern Value namereplace_errors(Value exception);
extern Value lookup_error(const char *name);
extern Value register_error(const char *name, Value handler);
extern Value CodecInfo;
extern Value lookup(const char *encoding);
ZX_NAME("register") extern Value codec_register(Value fn);
extern Value Codec;
extern Value StreamReader;
extern Value StreamWriter;
extern Value StreamReaderWriter;
extern Value StreamRecoder;
extern Value getreader(const char *encoding);
extern Value getwriter(const char *encoding);
// clang-format off
extern Value open(Value filename,
    ZX_OPTIONAL const char *mode,
    ZX_OPTIONAL const char *encoding,
    ZX_OPTIONAL const char *errors,
    ZX_OPTIONAL int buffering);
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
extern Value iterencode(Value iterator, const char *encoding,
    ZX_OPTIONAL const char *errors);
extern Value iterdecode(Value iterator, const char *encoding,
    ZX_OPTIONAL const char *errors);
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

#include "names.h"

#include "registry.h"
#include "handlers.h"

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
  return -1;
}

/* Decimal references contain at most seven digits (U+10FFFF). Write the
 * digits straight into the byte sequence, without per-character strings. */
static void emit_reference(Value out, unsigned point) {
  unsigned char digits[7];
  int n = 0;
  do {
    digits[n++] = '0' + point % 10;
    point /= 10;
  } while (point);
  zxv_append(out, zx('&'));
  zxv_append(out, zx('#'));
  while (n) {
    zxv_append(out, zx(digits[--n]));
  }
  zxv_append(out, zx(';'));
}

static Value encode_pair(Value codec, Value args) {
  Value input = zx_get(args, 0);
  if (!zxv_is_string(input)) {
    py_throw("TypeError", "expected a string");
  }
  Value handler = zx_get(args, 1);
  int kind = zx_number(codec), errors = policy(handler);
  int xml = zx_equal(handler, "xmlcharrefreplace") &&
            zx_equal(find_handler(handler), zx_get(error_handlers, XML_REFERENCE));
  /* The three encodings agree on ASCII. Count the prefix once, before
   * allocating output or looking for surrogate pairs and encoding errors. */
  size_t length = (size_t)zx_length(input), at = 0;
  while (at < length && zxv_char_code(input, at) < 128) {
    at++;
  }
  if (at == length) {
    Value bytes = zxv_new_bytes(zx(length));
    for (size_t i = 0; i < length; i++) {
      zx_set(bytes, i, zxv_char_code(input, i));
    }
    return py_tuple_from_array(zx_list(bytes, length));
  }
  int direct = !xml && kind == UTF8 && errors != IGNORE && errors != REPLACE;
  Value output = zx_array();
  if (!direct) {
    for (size_t i = 0; i < at; i++) {
      zxv_append(output, zx(zxv_char_code(input, i)));
    }
  }
  size_t count = at;
  while (at < length) {
    unsigned point = py_string_point(input, &at);
    count++;
    if (!encodable(kind, point)) {
      if (xml) {
        emit_reference(output, point);
        continue;
      }
      if (errors == IGNORE) {
        continue;
      }
      if (errors != REPLACE) {
        return encode_with_handler(input, kind, handler);
      }
      point = '?';
    }
    if (!direct) {
      emit_point(output, kind, point);
    }
  }
  Value bytes = direct ? utf8_bytes(input) : zxv_new_bytes(output);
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
static Value decode_with_handler(Value data, int utf8, int final, Value handler) {
  int escape = zx_equal(handler, "surrogateescape");
  Text out = {zx_array(), zx(""), 0};
  size_t at = 0, length = (size_t)zx_length(data);
  while (at < length) {
    unsigned first = (unsigned)byte_at(data, at);
    if (first < 128) {
      /* Keep handler positions in bytes while adding whole ASCII spans
       * to the existing text builder. Stop before the first non-ASCII byte. */
      unsigned short units[256];
      unsigned count = 0;
      do {
        units[count++] = (unsigned short)first;
        at++;
        if (at == length || count == 256) {
          break;
        }
        first = (unsigned)zx_number(zx_get(data, at));
      } while (first < 128);
      if (out.units) {
        zxv_append(out.parts, out.piece);
        out.piece = zx("");
        out.units = 0;
      }
      zxv_append(out.parts, zxv_units_from(units, count));
      continue;
    }
    const char *reason = "ordinal not in range(128)";
    size_t end = at + 1;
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
      unsigned low = zx_text_second_low(first), high = zx_text_second_high(first);
      while (end - at < size && bytes[end - at] >= low && bytes[end - at] <= high) {
        end++;
        low = 0x80;
        high = 0xbf;
      }
      reason = width == 1                ? "invalid start byte"
               : status == ZX_TEXT_SPLIT ? "unexpected end of data"
                                         : "invalid continuation byte";
    }
    if (escape) {
      append(&out, 0xdc00 + first);
      at++;
    } else {
      Value error = coding_error(1, utf8 ? UTF8 : ASCII, data, at, end, reason);
      if (zx_equal(handler, "strict")) {
        zxv_throw(error);
      }
      Value replacement = recover(handler, error, 1, length, &at);
      for (int i = 0; i < zx_length(replacement); i++) {
        append(&out, (unsigned)zx_char_code(replacement, i));
      }
    }
  }
  return py_tuple_from_array(zx_list(joined(&out), at));
}

static Value decode_pair(Value codec, Value args) {
  Value data = py_contiguous_bytes(zx_get(args, 0));
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "expected bytes-like input");
  }
  int kind = (int)zx_number(codec);
  Value handler = zx_get(args, 1);
  int errors = kind == LATIN1 ? 0 : policy(handler);
  if (errors < 0) {
    return decode_with_handler(data, kind == UTF8, zx_truth(zx_get(args, 2)), handler);
  }
  if (kind == UTF8) {
    Value request = zx_list(data, zx_get(args, 2), zx(errors == 2 ? 2 : !errors));
    Value result = zxv_protect(zxv_bind(utf8_result, request));
    if (!zx_truth(zx_get(result, 0))) {
      Value error = zx_get(result, 1);
      if (zx_equal(zx_get(error, "code"), "ERR_ENCODING_INVALID_ENCODED_DATA")) {
        /* The shared decoder reports failure without a Python exception.
         * Locate the first invalid span with the same scanner as callbacks. */
        return decode_with_handler(data, 1, zx_truth(zx_get(args, 2)), zx("strict"));
      }
      zxv_throw(error);
    }
    return zx_get(result, 1);
  }
  double invalid;
  Value result = zx_bytes_decode_single(data, kind == ASCII, errors, &invalid);
  if (invalid >= 0) {
    zxv_throw(coding_error(1, ASCII, data, invalid, invalid + 1,
                           "ordinal not in range(128)"));
  }
  return py_tuple_from_array(zx_list(result, zx_length(data)));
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
                 incremental_type(LATIN1, decoding, base));
}

#include "streams.h"

static void zx_module_init(void) {
  zxv_declared_public();
  error_handlers = zx_object();
  zxv_export("register_error", zxv_bind(register_handler, zx_null()));
  zxv_export("lookup_error", zxv_bind(lookup_handler, zx_null()));
  Value pass = builtin_handler("surrogatepass", SURROGATE_PASS);
  zx_set(pass, "__name__", zx("surrogatepass"));
  zxv_export("strict_errors", builtin_handler("strict", STRICT));
  zxv_export("ignore_errors", builtin_handler("ignore", IGNORE));
  zxv_export("replace_errors", builtin_handler("replace", REPLACE));
  zxv_export("backslashreplace_errors", builtin_handler("backslashreplace", BACKSLASH));
  zxv_export("xmlcharrefreplace_errors",
             builtin_handler("xmlcharrefreplace", XML_REFERENCE));
  zxv_export("namereplace_errors", builtin_handler("namereplace", NAME_REFERENCE));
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
  Value utf8 = zxv_bind(encode_pair, zx(UTF8));
  Value ascii = zxv_bind(encode_pair, zx(ASCII));
  Value latin1 = zxv_bind(encode_pair, zx(LATIN1));
  Value read_ascii = zxv_bind(decode_pair, zx(ASCII));
  Value read_latin1 = zxv_bind(decode_pair, zx(LATIN1));
  zxv_export("utf_8_encode", utf8);
  zxv_export("utf_8_decode", zxv_bind(decode_pair, zx(UTF8)));
  zxv_export("ascii_encode", ascii);
  zxv_export("ascii_decode", read_ascii);
  zxv_export("latin_1_encode", latin1);
  zxv_export("latin_1_decode", read_latin1);
  Value encoders = zx_list(utf8, ascii, latin1);
  Value decoders = zx_list(zxv_bind(complete_utf8, zx(UTF8)), read_ascii, read_latin1);
  Value codec = stream_type(CODEC, -1, zx_null());
  Value reader = stream_type(READER, -1, codec),
        writer = stream_type(WRITER, -1, codec);
  Value readers = stream_table(READER, reader), writers = stream_table(WRITER, writer);
  Value recoder = stream_type(RECODER, -1, zx_null());
  zxv_export("Codec", codec);
  zxv_export("StreamReader", reader);
  zxv_export("StreamWriter", writer);
  Value duplex = stream_type(DUPLEX, -1, zx_null());
  zxv_export("StreamReaderWriter", duplex);
  zxv_export("StreamRecoder", recoder);
  Value ctx = zx_array(), type = zxv_bind(codec_info, ctx);
  zx_set(ctx, 0, type);
  zx_set(type, "__name__", "CodecInfo");
  zx_set(type, "__module__", "codecs");
  zx_set(type, "_is_text_encoding", zx_bool(1));
  Value tables =
      zx_list(encoders, decoders, readers, writers, incremental_table(0, encoder_base),
              incremental_table(1, decoder_base));
  Value registry = zx_props("search", zx_array(), "cache", zx_object(), "type", type,
                            "tables", tables);
  zxv_export("CodecInfo", type);
  Value find = zxv_bind(lookup_codec, registry);
  zxv_define_property(find, zx("$aliases"),
                      zx_props("get", zxv_bind(alias_map, registry)));
  zxv_export("lookup", find);
  zxv_export("register", zxv_bind(register_search, registry));
  zxv_export("encode", zxv_bind(convert, zx_list(registry, zx_bool(0))));
  zxv_export("decode", zxv_bind(convert, zx_list(registry, zx_bool(1))));
  zxv_export("getencoder",
             zxv_bind(lookup_function, zx_list(registry, "getencoder", "encode")));
  zxv_export("getdecoder",
             zxv_bind(lookup_function, zx_list(registry, "getdecoder", "decode")));
  Value encoder = zxv_bind(lookup_function, zx_list(registry, "getincrementalencoder",
                                                    "incrementalencoder"));
  Value decoder = zxv_bind(lookup_function, zx_list(registry, "getincrementaldecoder",
                                                    "incrementaldecoder"));
  zxv_export("getincrementalencoder", encoder);
  zxv_export("getincrementaldecoder", decoder);
  zxv_export("iterencode", zxv_bind(iter_convert, zx_list(encoder, zx_bool(0))));
  zxv_export("iterdecode", zxv_bind(iter_convert, zx_list(decoder, zx_bool(1))));
  zxv_export("getreader",
             zxv_bind(lookup_function, zx_list(registry, "getreader", "streamreader")));
  zxv_export("getwriter",
             zxv_bind(lookup_function, zx_list(registry, "getwriter", "streamwriter")));
  zxv_export("open", zxv_bind(open_codec_file, zx_list(registry, duplex)));
  zxv_export("EncodedFile", zxv_bind(encoded_file, zx_list(recoder, registry)));
}
