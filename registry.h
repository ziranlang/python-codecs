/* The Python codec registry belongs to the imported module. Cache successful
 * searches by normalized spelling, not by the codec's canonical name. */
static Value positional_argument(Value args, const char *function) {
  Value kw;
  size_t count = py_split_args(args, &kw);
  if (!py_absent(kw)) {
    py_throw_val("TypeError", zx_join(function, "() takes no keyword arguments"));
  }
  if (count != 1) {
    py_throw_val("TypeError", zx_join(function, "() takes exactly one argument (",
                                      py_digits(count), " given)"));
  }
  return zx_get(args, 0);
}

/* Both CodecInfo and the iterator factories have two required arguments.
 * Unknown keywords are passed to the incremental constructor only for iterators. */
static Value codec_arguments(Value args, size_t n, Value kw, const char *function,
                             const char *const *names, int count, int forward) {
  Value extra = zx_object();
  if (!py_absent(kw)) {
    Value keys = zxv_keys(kw);
    for (int i = 0; i < zx_length(keys); i++) {
      Value key = zx_get(keys, i);
      int j = 0;
      while (j < count && !zx_equal(key, names[j])) {
        j++;
      }
      if (j == count) {
        if (!forward) {
          py_throw_val(
              "TypeError",
              zx_join(function, "() got an unexpected keyword argument '", key, "'"));
        }
        zx_set(extra, key, zx_get(kw, key));
      } else if (j < n) {
        py_throw_val(
            "TypeError",
            zx_join(function, "() got multiple values for argument '", key, "'"));
      }
    }
  }
  int first =
      zx_equal(py_arg(args, n, 0, kw, names[0], zx_undefined()), zx_undefined());
  int second =
      zx_equal(py_arg(args, n, 1, kw, names[1], zx_undefined()), zx_undefined());
  if (first && second) {
    py_throw_val("TypeError",
                 zx_join(function, "() missing 2 required positional arguments: '",
                         names[0], "' and '", names[1], "'"));
  }
  if (first || second) {
    py_throw_val("TypeError",
                 zx_join(function, "() missing 1 required positional argument: '",
                         names[first ? 0 : 1], "'"));
  }
  return extra;
}

static Value codec_info(Value context, Value args) {
  const char *names[] = {"encode",
                         "decode",
                         "streamreader",
                         "streamwriter",
                         "incrementalencoder",
                         "incrementaldecoder",
                         "name",
                         "_is_text_encoding"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  codec_arguments(args, n, kw, "CodecInfo.__new__", names, 8, 0);
  if (n > 7) {
    py_throw_val(
        "TypeError",
        zx_join("CodecInfo.__new__() takes from 3 to 8 positional arguments but ",
                py_digits(n + 1), " were given"));
  }
  Value info = py_tuple_from_array(zx_array());
  zx_set(info, "$type", zx_get(context, 0));
  for (int i = 0; i < 8; i++) {
    Value field = i < 2 ? py_require_arg(args, n, i, kw, names[i])
                        : py_arg(args, n, i, kw, names[i], zx_null());
    if (i < 4) {
      zxv_append(info, field);
    }
    if (i == 7 && py_absent(field)) {
      field = zx_bool(1);
    }
    zx_set(info, names[i], field);
  }
  return info;
}

static Value register_search(Value registry, Value args) {
  Value fn = positional_argument(args, "_codecs.register");
  if (!zx_equal(zxv_typeof(fn), "function")) {
    py_throw("TypeError", "argument must be callable");
  }
  zxv_append(zx_get(registry, "search"), fn);
  return zx_null();
}

#include "alias_data.h"

static Value alias_map(Value registry, Value args) {
  (void)args;
  Value aliases = zx_get(registry, "aliases");
  if (py_absent(aliases)) {
    aliases = zxv_new_map(zx_array());
    for (unsigned i = 0; i < sizeof codec_alias_groups / sizeof codec_alias_groups[0];
         i++) {
      Value name = zx(codec_alias_groups[i][0]);
      Value keys = zx_method(zx(codec_alias_groups[i][1]), "split", " ");
      for (int j = 0; j < zx_length(keys); j++) {
        zx_method(aliases, "set", zx_get(keys, j), name);
      }
    }
    zx_set(registry, "aliases", aliases);
  }
  return aliases;
}

static Value find_codec(Value registry, Value name) {
  if (!zxv_is_string(name)) {
    py_throw_val("TypeError",
                 zx_join("lookup() argument must be str, not ", py_type_name(name)));
  }
  for (int i = 0; i < zx_length(name); i++) {
    if (!zx_char_code(name, i)) {
      py_throw("ValueError", "embedded null character");
    }
  }
  Value key = py_lower(normalize_name(name));
  Value cache = zx_get(registry, "cache"), slot = zx_join("$", key);
  Value info = zx_get(cache, slot);
  if (!py_absent(info)) {
    return info;
  }
  int kind = canonical_encoding(key);
  if (kind < 0 || !py_absent(zx_get(registry, "aliases"))) {
    kind = encoding_kind(key, alias_map(registry, zx_null()));
  }
  if (kind >= 0) {
    const char *canonical[] = {"utf-8", "ascii", "iso8859-1"};
    Value fields = zx_array();
    for (int i = 0; i < 6; i++) {
      zxv_append(fields, zx_get(zx_get(zx_get(registry, "tables"), i), kind));
    }
    zxv_append(fields, zx(canonical[kind]));
    info = zxv_call(zx_get(registry, "type"), fields);
  } else {
    Value search = zx_get(registry, "search");
    for (int i = 0; i < zx_length(search); i++) {
      info = zxv_call1(zx_get(search, i), key);
      if (py_absent(info)) {
        continue;
      }
      if (!zxv_is_array(info) || !zx_truth(zx_get(info, "$tuple")) ||
          zx_length(info) != 4) {
        py_throw("TypeError", "codec search functions must return 4-tuples");
      }
      break;
    }
    if (py_absent(info)) {
      py_throw_val("LookupError", zx_join("unknown encoding: ", name));
    }
  }
  zx_set(cache, slot, info);
  return info;
}

static Value lookup_codec(Value registry, Value args) {
  return find_codec(registry, positional_argument(args, "_codecs.lookup"));
}

static Value lookup_function(Value context, Value args) {
  const char *const names[] = {"encoding"};
  Value kw, fn = zx_get(context, 1), field = zx_get(context, 2);
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, n, names, 1);
  Value key = py_arg(args, n, 0, kw, "encoding", zx_undefined());
  if (zx_equal(key, zx_undefined())) {
    py_throw_val("TypeError",
                 zx_join(fn, "() missing 1 required positional argument: 'encoding'"));
  }
  if (n > 1) {
    py_throw_val("TypeError", zx_join(fn, "() takes 1 positional argument but ",
                                      py_digits(n), " were given"));
  }
  Value value = zx_get(find_codec(zx_get(context, 0), key), field);
  if (zx_equal(value, zx_undefined())) {
    py_throw_val("AttributeError",
                 zx_join("'tuple' object has no attribute '", field, "'"));
  }
  if (py_absent(value) && (zx_equal(field, "incrementalencoder") ||
                           zx_equal(field, "incrementaldecoder"))) {
    py_throw_val("LookupError", key);
  }
  return value;
}

static Value convert(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value input = py_require_arg(args, n, 0, kw, "obj");
  Value name = py_arg(args, n, 1, kw, "encoding", zx("utf-8"));
  Value errors = py_arg(args, n, 2, kw, "errors", zx_undefined());
  int decoding = zx_truth(zx_get(ctx, 1));
  Value fn = zx_get(find_codec(zx_get(ctx, 0), name), decoding);
  Value pair = zx_equal(errors, zx_undefined()) ? zxv_call1(fn, input)
                                                : zxv_call2(fn, input, errors);
  if (!zxv_is_array(pair) || !zx_truth(zx_get(pair, "$tuple")) ||
      zx_length(pair) != 2) {
    py_throw("TypeError", decoding ? "decoder must return a tuple (object,integer)"
                                   : "encoder must return a tuple (object,integer)");
  }
  return zx_get(pair, 0);
}

/* As in a Python generator, the first next() creates the codec and opens the
 * source. Never read past a nonempty result. Finalize once, including on an
 * empty input, and leave the iterator closed if the source or codec raises. */
static Value next_input(Value source, Value args) {
  (void)args;
  return zx_method(source, "__next__");
}

static int take_input(Value source, Value *value) {
  if (zx_equal(zxv_typeof(zx_get(source, "next")), "function")) {
    Value step = zx_method(source, "next");
    *value = zx_get(step, "value");
    return !zx_truth(zx_get(step, "done"));
  }
  Value result = zxv_protect(zxv_bind(next_input, source));
  *value = zx_get(result, 1);
  if (zx_truth(zx_get(result, 0))) {
    return 1;
  }
  if (!zx_equal(zx_get(*value, "kind"), "StopIteration")) {
    zxv_throw(*value);
  }
  return 0;
}

static Value codec_step(Value state, Value args) {
  (void)args;
  Value end = zx_props("done", zx_bool(1), "value", zx_undefined());
  if (zx_truth(zx_get(state, "closed"))) {
    return end;
  }
  zx_set(state, "closed", zx_bool(1));
  int decoding = zx_truth(zx_get(state, "decoding"));
  Value codec = zx_get(state, "codec"), source = zx_get(state, "source");
  if (py_absent(codec)) {
    Value factory = zx_get(state, "factory");
    Value type = zxv_call1(factory, zx_get(state, "name"));
    codec = zxv_call(type, zx_get(state, "options"));
    if (zxv_is_array(source)) {
      source = py_list_iterator(source);
    } else if (zxv_is_string(source)) {
      source = py_list_iterator(py_string_characters(source));
    } else if (!py_absent(source) &&
               zx_equal(zxv_typeof(zx_get(source, "__iter__")), "function")) {
      source = zx_method(source, "__iter__");
    } else if (py_absent(source) || py_is_real(source)) {
      py_throw_val("TypeError",
                   zx_join("'", py_type_name(source), "' object is not iterable"));
    } else if (!zx_equal(zxv_typeof(zx_get(source, "next")), "function")) {
      source = py_list_iterator(py_to_array(source));
    }
    zx_set(state, "codec", codec);
    zx_set(state, "source", source);
  }
  Value fn = zx_get(codec, decoding ? "decode" : "encode"), input;
  while (take_input(source, &input)) {
    Value out = zxv_call1(fn, input);
    if (py_truth(out)) {
      zx_set(state, "closed", zx_bool(0));
      return zx_props("done", zx_bool(0), "value", out);
    }
  }
  Value tail = zxv_call2(fn, decoding ? zxv_new_bytes(zx(0)) : zx(""), zx_bool(1));
  return py_truth(tail) ? zx_props("done", zx_bool(0), "value", tail) : end;
}

static Value iter_convert(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"iterator", "encoding", "errors"};
  const char *fn = zx_truth(zx_get(ctx, 1)) ? "iterdecode" : "iterencode";
  Value extra = codec_arguments(args, n, kw, fn, names, 3, 1);
  if (n > 3) {
    py_throw_val("TypeError",
                 zx_join(fn, "() takes from 2 to 3 positional arguments but ",
                         py_digits(n), " were given"));
  }
  Value source = py_require_arg(args, n, 0, kw, "iterator");
  Value name = py_require_arg(args, n, 1, kw, "encoding");
  Value options = zx_list(py_arg(args, n, 2, kw, "errors", zx("strict")));
  if (zx_length(zxv_keys(extra))) {
    zxv_append(options, zx_props("$keywords", extra));
  }
  Value state = zx_props("source", source, "name", name, "options", options, "factory",
                         zx_get(ctx, 0), "decoding", zx_get(ctx, 1));
  Value it =
      zx_props("next", zxv_bind(codec_step, state), "$iteratorName", "generator");
  zx_set(it, "__iter__", zxv_bind(py_iterator_self, it));
  return it;
}
