/* Stream adapters for Python's codecs module. Keep incomplete encoded bytes
 * separate from decoded text that has been read ahead but not yet returned. */
#include "../python-string/py_unicode.h"

enum { CODEC, READER, WRITER, DUPLEX, RECODER };

static Value stream_method(Value self, Value name, Value args) {
  return zxv_invoke_values(zx_get(self, name), args);
}

static Value codec_abstract(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"input", "errors"};
  py_validate_keywords(kw, n, names, 2);
  py_require_arg(args, n, 0, kw, "input");
  if (n > 2) {
    py_throw("TypeError", "expected input and optional errors");
  }
  zxv_throw(zx_call(
      zx_get(zxv_import("ziran/python/exceptions.c", "types"), "NotImplementedError")));
  return zx_null();
}

static Value stream_reset(Value self, Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "reset takes no arguments");
  }
  int mode = zx_number(zx_get(self, "$mode"));
  if (mode == READER) {
    zx_set(self, "bytebuffer", zxv_new_bytes(zx(0)));
    zx_set(self, "charbuffer", zx_get(self, "_empty_charbuffer"));
    zx_set(self, "linebuffer", zx_null());
  } else if (mode >= DUPLEX) {
    zx_method(zx_get(self, "reader"), "reset");
    zx_method(zx_get(self, "writer"), "reset");
  }
  return zx_null();
}

static Value stream_seek(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"offset", "whence"};
  py_validate_keywords(kw, n, names, 2);
  if (n > 2) {
    py_throw("TypeError", "seek takes at most two arguments");
  }
  Value offset = py_require_arg(args, n, 0, kw, "offset");
  Value whence = py_arg(args, n, 1, kw, "whence", zx(0));
  int mode = zx_number(zx_get(self, "$mode"));
  if (mode == RECODER) {
    zx_method(zx_get(self, "reader"), "seek", offset, whence);
    zx_method(zx_get(self, "writer"), "seek", offset, whence);
  } else {
    zx_method(zx_get(self, "stream"), "seek", offset, whence);
    int rewind = !zx_truth(offset) && !zx_truth(whence);
    if (mode == DUPLEX) {
      zx_method(zx_get(self, "reader"), "reset");
      if (rewind) {
        zx_method(zx_get(self, "writer"), "reset");
      }
    } else if (mode == READER || rewind) {
      zx_method(self, "reset");
    }
  }
  return zx_null();
}

static Value stream_bytes(Value data, size_t start, size_t count) {
  Value out = zxv_new_bytes(zx(count));
  for (size_t i = 0; i < count; i++) {
    zx_set(out, i, zx_get(data, start + i));
  }
  return out;
}

static Value join_buffers(Value items) {
  Value bytes = zx_array();
  for (int i = 0; i < zx_length(items); i++) {
    Value part = py_contiguous_bytes(zx_get(items, i));
    if (!py_is_bytes(part)) {
      py_throw("TypeError", "a bytes-like object is required");
    }
    for (int j = 0; j < zx_length(part); j++) {
      zxv_append(bytes, zx_get(part, j));
    }
  }
  return zxv_new_bytes(bytes);
}

static Value stream_write(Value self, Value args) {
  int mode = zx_number(zx_get(self, "$mode"));
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {mode == WRITER ? "object" : "data"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "write takes one argument");
  }
  Value data = py_require_arg(args, n, 0, kw, names[0]);
  if (mode != DUPLEX) {
    Value fn = zx_get(self, mode == RECODER ? "decode" : "encode");
    data = zx_get(zx_call(fn, data, zx_get(self, "errors")), 0);
  }
  if (mode != WRITER) {
    return zx_method(zx_get(self, "writer"), "write", data);
  }
  zx_method(zx_get(self, "stream"), "write", data);
  return zx_null();
}

static Value stream_writelines(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"list"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "writelines takes one argument");
  }
  Value data = py_require_arg(args, n, 0, kw, "list");
  int mode = zx_number(zx_get(self, "$mode"));
  if (mode == DUPLEX) {
    return zx_method(zx_get(self, "writer"), "writelines", data);
  }
  Value parts = py_to_array(data);
  if (mode == RECODER) {
    return stream_write(self, zx_list(join_buffers(parts)));
  }
  for (int i = 0; i < zx_length(parts); i++) {
    if (!zxv_is_string(zx_get(parts, i))) {
      py_throw("TypeError", "expected str instance");
    }
  }
  zx_method(self, "write", py_join(zx(""), parts));
  return zx_null();
}

/* Binary transforms use bytes for the decoded side as well. Unlike text,
 * their line boundaries are limited to CR, LF and CRLF. */
static Value buffer_lines(Value data, int keep) {
  if (!py_is_bytes(data)) {
    return py_split_lines(data, keep, 0);
  }
  Value out = zx_array();
  int start = 0, n = zx_length(data);
  for (int i = 0; i < n; i++) {
    int ch = byte_at(data, i);
    if (ch == 10 || ch == 13) {
      int end = i;
      if (ch == 13 && i + 1 < n && byte_at(data, i + 1) == 10) {
        i++;
      }
      zxv_append(out, stream_bytes(data, start, (keep ? i + 1 : end) - start));
      start = i + 1;
    }
  }
  if (start < n) {
    zxv_append(out, stream_bytes(data, start, n - start));
  }
  return out;
}

static Value buffer_concat(Value a, Value b) {
  if (py_is_bytes(a)) {
    return join_buffers(zx_list(a, b));
  }
  if (!zxv_is_string(b)) {
    py_throw_val("TypeError", zx_join("can only concatenate str (not \"",
                                      py_type_name(b), "\") to str"));
  }
  return zx_join(a, b);
}

static Value buffer_tail(Value data, size_t at) {
  return py_is_bytes(data) ? stream_bytes(data, at, zx_length(data) - at)
                           : zxv_units_after(data, at);
}

static Value decode_chunk(Value ctx, Value args) {
  (void)args;
  Value self = zx_get(ctx, 0);
  return zx_method(self, "decode", zx_get(ctx, 1), zx_get(self, "errors"));
}

static Value decode_line(Value self, Value data) {
  Value result = zxv_protect(zxv_bind(decode_chunk, zx_list(self, data)));
  Value item = zx_get(result, 1);
  if (zx_truth(zx_get(result, 0))) {
    return item;
  }
  if (zx_equal(zx_get(item, "kind"), "UnicodeDecodeError")) {
    double end = zx_number(zx_get(item, "start"));
    if (end > 0 && end <= zx_length(data)) {
      Value prefix = stream_bytes(data, 0, end);
      Value pair = zx_method(self, "decode", prefix, zx_get(self, "errors"));
      if (zx_length(buffer_lines(zx_get(pair, 0), 1)) > 1) {
        return pair;
      }
    }
  }
  zxv_throw(item);
  return zx_null();
}

/* A character limit counts code points, while the stream is read in bytes. */
static Value read_chars(Value self, int size, int count, int firstline) {
  Value stream = zx_get(self, "stream"), text = zx_get(self, "charbuffer");
  Value lines = zx_get(self, "linebuffer");
  Value empty = zx_get(self, "_empty_charbuffer");
  int binary = py_is_bytes(empty);
  if (!py_absent(lines)) {
    text = binary ? join_buffers(lines) : py_join(empty, lines);
    zx_set(self, "linebuffer", zx_null());
    zx_set(self, "charbuffer", text);
  }
  size_t at = 0;
  int have = 0;
  for (;;) {
    if (count >= 0) {
      while (at < zx_length(text) && have < count) {
        if (binary) {
          at++;
        } else {
          py_string_point(text, &at);
        }
        have++;
      }
      if (have == count) {
        break;
      }
    }
    Value chunk =
        size < 0 ? zx_method(stream, "read") : zx_method(stream, "read", size);
    Value data = zx_get(self, "bytebuffer");
    data = zx_length(data) ? join_buffers(zx_list(data, chunk)) : chunk;
    if (!zx_length(data)) {
      break;
    }
    Value pair = firstline ? decode_line(self, data)
                           : zx_method(self, "decode", data, zx_get(self, "errors"));
    double used = zx_number(zx_get(pair, 1));
    if (!(used >= 0 && used <= zx_length(data)) || floor(used) != used) {
      py_throw("ValueError", "invalid decoded byte count");
    }
    zx_set(self, "bytebuffer", stream_bytes(data, used, zx_length(data) - used));
    text = buffer_concat(text, zx_get(pair, 0));
    if (!zx_length(chunk)) {
      break;
    }
  }
  if (count < 0 || have < count) {
    zx_set(self, "charbuffer", empty);
    return text;
  }
  zx_set(self, "charbuffer", buffer_tail(text, at));
  return binary ? stream_bytes(text, 0, at) : zxv_units(text, 0, at);
}

static Value read_line(Value self, Value size, int keep) {
  Value buffered = zx_get(self, "linebuffer");
  if (!py_absent(buffered)) {
    Value first = zx_get(buffered, 0);
    if (zx_length(buffered) == 2) {
      zx_set(self, "charbuffer", zx_get(buffered, 1));
      zx_set(self, "linebuffer", zx_null());
    } else {
      zx_set(self, "linebuffer", zxv_range(buffered, 1, zx_length(buffered) - 1));
    }
    return keep ? first : zx_get(buffer_lines(first, 0), 0);
  }
  int width = zx_truth(size) ? (int)zx_number(size) : 72;
  Value text = zx_get(self, "_empty_charbuffer");
  for (;;) {
    Value part = read_chars(self, width, width, 1);
    text = buffer_concat(text, part);
    int last = zx_length(part) - 1;
    if (last >= 0 &&
        (py_is_bytes(part) ? byte_at(part, last) : zx_char_code(part, last)) == '\r') {
      text = buffer_concat(text, read_chars(self, 1, 1, 0));
    }
    Value lines = buffer_lines(text, 1);
    if (zx_length(lines)) {
      Value first = zx_get(lines, 0), body = zx_get(buffer_lines(first, 0), 0);
      if (zx_length(first) != zx_length(body)) {
        Value rest = zx_get(self, "charbuffer");
        if (zx_length(lines) > 2) {
          int last = zx_length(lines) - 1;
          zx_set(lines, last, buffer_concat(zx_get(lines, last), rest));
          zx_set(self, "linebuffer", zxv_range(lines, 1, last));
          zx_set(self, "charbuffer", zx_null());
        } else {
          zx_set(self, "charbuffer",
                 buffer_concat(buffer_tail(text, zx_length(first)), rest));
        }
        return keep ? first : body;
      }
    }
    if (!zx_length(part) || !py_absent(size)) {
      return text;
    }
    if (width < 8000) {
      width *= 2;
    }
  }
}

static Value stream_read(Value ctx, Value args) {
  Value self = zx_get(ctx, 0), method = zx_get(ctx, 1), kw;
  int mode = zx_number(zx_get(self, "$mode"));
  int all = zx_equal(method, "readlines"), single = zx_equal(method, "readline");
  const char *names[] = {all ? "sizehint" : "size",
                         all || single ? "keepends" : "chars", "firstline"};
  size_t n = py_split_args(args, &kw), limit = mode != READER  ? 1
                                               : all || single ? 2
                                                               : 3;
  py_validate_keywords(kw, n, names, limit);
  if (n > limit) {
    py_throw("TypeError", "too many positional arguments");
  }
  Value size = py_arg(args, n, 0, kw, names[0], all || single ? zx_null() : zx(-1));
  if (mode != READER) {
    Value reader = zx_get(self, "reader");
    Value text = mode == RECODER && all ? zx_method(reader, "read")
                                        : stream_method(reader, method, zx_list(size));
    if (mode == DUPLEX) {
      return text;
    }
    Value data =
        zx_get(zx_call(zx_get(self, "encode"), text, zx_get(self, "errors")), 0);
    if (!all) {
      return data;
    }
    double invalid;
    Value units = zx_bytes_decode_single(data, 0, 0, &invalid);
    Value parts = py_split_lines(units, 1, 1), result = zx_array();
    int pos = 0;
    for (int i = 0; i < zx_length(parts); i++) {
      int len = zx_length(zx_get(parts, i));
      zxv_append(result, stream_bytes(data, pos, len));
      pos += len;
    }
    return result;
  }
  if (all || single) {
    int keep = zx_truth(py_arg(args, n, 1, kw, "keepends", zx_bool(1)));
    return all ? buffer_lines(read_chars(self, -1, -1, 0), keep)
               : read_line(self, size, keep);
  }
  int count = zx_number(py_arg(args, n, 1, kw, "chars", zx(-1)));
  int firstline = zx_truth(py_arg(args, n, 2, kw, "firstline", zx_bool(0)));
  return read_chars(self, zx_number(size), count < 0 ? (int)zx_number(size) : count,
                    firstline);
}

static Value stream_iter(Value self, Value args) {
  (void)args;
  return self;
}

static Value stream_next(Value self, Value args) {
  (void)args;
  Value line = zx_method(self, "readline");
  if (!zx_length(line)) {
    zxv_throw(zx_call(
        zx_get(zxv_import("ziran/python/exceptions.c", "types"), "StopIteration")));
  }
  return line;
}

static Value stream_exit(Value self, Value args) {
  (void)args;
  zx_method(zx_get(self, "stream"), "close");
  return zx_null();
}

static Value stream_attribute(Value self, Value args) {
  return zx_get(zx_get(self, "stream"), zx_get(args, 0));
}

static Value stream_new(Value ctx, Value args) {
  const char *simple[] = {"stream", "errors"};
  const char *both[] = {"stream", "Reader", "Writer", "errors"};
  const char *convert[] = {"stream", "encode", "decode", "Reader", "Writer", "errors"};
  int mode = zx_number(zx_get(ctx, 0));
  Value type = zx_get(ctx, 1), kw;
  size_t n = py_split_args(args, &kw);
  const char **names = mode == RECODER ? convert : mode == DUPLEX ? both : simple;
  size_t limit = mode == RECODER ? 6 : mode == DUPLEX ? 4 : mode == CODEC ? 0 : 2;
  py_validate_keywords(kw, n, names, limit);
  if (n > limit) {
    py_throw("TypeError", "too many positional arguments");
  }
  Value self = zx_props("$mode", mode, "$type", type);
  if (mode <= WRITER) {
    zx_set(self, "encode", zx_get(ctx, 2));
    zx_set(self, "decode", zx_get(ctx, 3));
  }
  if (mode == CODEC) {
    return self;
  }
  Value stream = py_require_arg(args, n, 0, kw, "stream");
  Value errors = py_arg(args, n, limit - 1, kw, "errors", zx("strict"));
  zx_set(self, "stream", stream);
  zx_set(self, "errors", errors);
  if (mode == READER) {
    zxv_set_prototype(self, type);
    /* A reset reuses the empty value selected when the reader was created. */
    Value factory = zx_get(type, "charbuffertype");
    Value empty = zx_equal(factory, zx_undefined()) ? zx("") : zx_call(factory);
    zx_set(self, "_empty_charbuffer", empty);
    stream_reset(self, zx_array());
  }
  if (mode == RECODER) {
    zx_set(self, "encode", py_require_arg(args, n, 1, kw, "encode"));
    zx_set(self, "decode", py_require_arg(args, n, 2, kw, "decode"));
    zx_set(self, "data_encoding", "unknown");
    zx_set(self, "file_encoding", "unknown");
  }
  if (mode == DUPLEX) {
    zx_set(self, "encoding", "unknown");
  }
  if (mode >= DUPLEX) {
    Value reader = py_require_arg(args, n, limit - 3, kw, "Reader");
    Value writer = py_require_arg(args, n, limit - 2, kw, "Writer");
    zx_set(self, "reader", zx_call(reader, stream, errors));
    zx_set(self, "writer", zx_call(writer, stream, errors));
  }
  if (mode != WRITER) {
    zx_set(self, "read", zxv_bind(stream_read, zx_list(self, "read")));
    zx_set(self, "readline", zxv_bind(stream_read, zx_list(self, "readline")));
    zx_set(self, "readlines", zxv_bind(stream_read, zx_list(self, "readlines")));
    zx_set(self, "__iter__", zxv_bind(stream_iter, self));
    zx_set(self, "__next__", zxv_bind(stream_next, self));
  }
  if (mode != READER) {
    zx_set(self, "write", zxv_bind(stream_write, self));
    zx_set(self, "writelines", zxv_bind(stream_writelines, self));
  }
  zx_set(self, "seek", zxv_bind(stream_seek, self));
  zx_set(self, "reset", zxv_bind(stream_reset, self));
  zx_set(self, "__getattr__", zxv_bind(stream_attribute, self));
  zx_set(self, "__enter__", zxv_bind(stream_iter, self));
  zx_set(self, "__exit__", zxv_bind(stream_exit, self));
  return self;
}

static Value stream_type(int mode, int kind, Value base) {
  const char *names[] = {"Codec", "StreamReader", "StreamWriter", "StreamReaderWriter",
                         "StreamRecoder"};
  Value ctx = zx_list(mode);
  Value type = zxv_bind(stream_new, ctx);
  zx_set(ctx, 1, type);
  zx_set(type, "__name__", names[mode]);
  zx_set(type, "__module__",
         kind == UTF8     ? "encodings.utf_8"
         : kind == ASCII  ? "encodings.ascii"
         : kind == LATIN1 ? "encodings.latin_1"
                          : "codecs");
  if (!py_absent(base)) {
    zx_set(type, "__base__", base);
    if (mode == READER && kind >= 0) {
      zxv_set_prototype(type, base);
    }
  }
  if (mode <= WRITER) {
    Value abstract = zxv_bind(codec_abstract, zx_null());
    zx_set(ctx, 2,
           kind < 0 || (kind == UTF8 && mode == READER)
               ? abstract
               : zxv_bind(encode_pair, zx(kind)));
    zx_set(ctx, 3,
           kind < 0 || (kind == UTF8 && mode == WRITER)
               ? abstract
               : zxv_bind(decode_pair, zx(kind)));
  }
  if (mode == DUPLEX) {
    zx_set(type, "encoding", "unknown");
  }
  if (mode == RECODER) {
    zx_set(type, "data_encoding", "unknown");
    zx_set(type, "file_encoding", "unknown");
  }
  return type;
}

static Value stream_table(int mode, Value base) {
  return zx_list(stream_type(mode, UTF8, base), stream_type(mode, ASCII, base),
                 stream_type(mode, LATIN1, base));
}

static Value encoded_file(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"file", "data_encoding", "file_encoding", "errors"};
  py_validate_keywords(kw, n, names, 4);
  if (n > 4) {
    py_throw("TypeError", "EncodedFile takes at most four arguments");
  }
  Value file = py_require_arg(args, n, 0, kw, "file");
  Value data = py_require_arg(args, n, 1, kw, "data_encoding");
  Value name = py_arg(args, n, 2, kw, "file_encoding", zx_null());
  if (py_absent(name)) {
    name = data;
  }
  Value errors = py_arg(args, n, 3, kw, "errors", zx("strict"));
  Value registry = zx_get(ctx, 1);
  Value front = find_codec(registry, data), back = find_codec(registry, name);
  Value self =
      zx_call(zx_get(ctx, 0), file, zx_get(front, "encode"), zx_get(front, "decode"),
              zx_get(back, "streamreader"), zx_get(back, "streamwriter"), errors);
  zx_set(self, "data_encoding", data);
  zx_set(self, "file_encoding", name);
  return self;
}

/* An encoded open owns a binary file. Both codec lookup and constructing the
 * stream wrappers can run Python callbacks, so protect the entire operation
 * after opening the file and close the handle on any failure. */
static Value wrap_file(Value request, Value args) {
  (void)args;
  Value ctx = zx_get(request, 0), file = zx_get(request, 1), name = zx_get(request, 2);
  Value info = find_codec(zx_get(ctx, 0), name);
  Value wrapped = zx_call(zx_get(ctx, 1), file, zx_get(info, "streamreader"),
                          zx_get(info, "streamwriter"), zx_get(request, 3));
  zx_set(wrapped, "encoding", name);
  return wrapped;
}

static Value open_codec_file(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"filename", "mode", "encoding", "errors", "buffering"};
  py_validate_keywords(kw, n, names, 5);
  if (n > 5) {
    py_throw_val("TypeError",
                 zx_join("open() takes from 1 to 5 positional arguments but ",
                         py_digits(n), " were given"));
  }
  Value path = py_require_arg(args, n, 0, kw, "filename");
  Value mode = py_arg(args, n, 1, kw, "mode", zx("r"));
  Value name = py_arg(args, n, 2, kw, "encoding", zx_null());
  Value errors = py_arg(args, n, 3, kw, "errors", zx("strict"));
  Value buffering = py_arg(args, n, 4, kw, "buffering", zx(-1));
  if (!py_absent(name) && zxv_find(mode, zx("b"), 0) < 0) {
    mode = zx_join(mode, "b");
  }
  Value file =
      zx_call(zxv_import("ziran/python/builtin_io.c", "open"), path, mode, buffering);
  if (py_absent(name)) {
    return file;
  }
  Value result = zxv_protect(zxv_bind(wrap_file, zx_list(ctx, file, name, errors)));
  if (!zx_truth(zx_get(result, 0))) {
    zx_method(file, "close");
    zxv_throw(zx_get(result, 1));
  }
  return zx_get(result, 1);
}
