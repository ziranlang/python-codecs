#include "../python/py_common.h"
#include "../python/py_text.h"
#include <zx.h>

#include "names.h"

extern Value normalize_encoding(Value encoding);
extern Value search_function(Value encoding);
extern Value CodecRegistryError;
extern Value utf_8;
extern Value aliases;

static Value encoding_argument(Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"encoding"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "expected one encoding name");
  }
  return py_require_arg(args, n, 0, kw, "encoding");
}

static Value normalize(Value unused, Value args) {
  (void)unused;
  return normalize_name(encoding_argument(args));
}

/* A registry entry is a new tuple with the codec's shared functions and
 * classes. Keep the direct package API independent of the lookup cache. */
static Value new_entry(Value codec) {
  Value fields = py_to_array(codec);
  zxv_append(fields, zx_get(codec, "incrementalencoder"));
  zxv_append(fields, zx_get(codec, "incrementaldecoder"));
  zxv_append(fields, zx_get(codec, "name"));
  return zxv_call(zxv_import("./codecs.c", "CodecInfo"), fields);
}

static Value utf8_entry(Value module, Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "getregentry() takes no arguments");
  }
  Value fields = zx_list(zx_get(module, "encode"), zx_get(module, "decode"),
                         zx_get(module, "StreamReader"), zx_get(module, "StreamWriter"),
                         zx_get(module, "IncrementalEncoder"),
                         zx_get(module, "IncrementalDecoder"), "utf-8");
  return zxv_call(zxv_import("./codecs.c", "CodecInfo"), fields);
}

static Value utf8_module(void) {
  Value codec = zx_call(zxv_import("./codecs.c", "lookup"), "utf_8");
  Value module = zx_props("__name__", "encodings.utf_8", "encode",
                          zx_get(codec, "encode"), "decode", zx_get(codec, "decode"),
                          "StreamReader", zx_get(codec, "streamreader"), "StreamWriter",
                          zx_get(codec, "streamwriter"), "IncrementalEncoder",
                          zx_get(codec, "incrementalencoder"), "IncrementalDecoder",
                          zx_get(codec, "incrementaldecoder"));
  zx_set(module, "getregentry", zxv_bind(utf8_entry, module));
  return module;
}

/* Unlike codecs.lookup, direct package search does not lowercase the
 * spelling or consult user callbacks. Its cache keeps the original input
 * as the key, including distinctions between str and bytes. */
static Value search(Value context, Value args) {
  Value cache = zx_get(context, 0), aliases = zx_get(context, 1);
  Value name = encoding_argument(args), key = normalize_name(name);
  Value slot;
  if (py_is_bytes(name)) {
    Value decoded = zx_call(zxv_import("./codecs.c", "ascii_decode"), name);
    slot = zx_join("b:", zx_get(decoded, 0));
  } else {
    slot = zx_join("s:", name);
  }
  Value found = zx_get(cache, slot);
  if (!zx_equal(found, zx_undefined())) {
    return found;
  }
  int kind = encoding_kind(key, aliases);
  if (kind < 0) {
    zx_set(cache, slot, zx_null());
    return zx_null();
  }
  const char *modules[] = {"utf_8", "ascii", "latin_1"};
  int normalized = zx_equal(key, name);
  Value codec =
      zx_call(zxv_import("./codecs.c", "lookup"), normalized ? key : zx(modules[kind]));
  if (!normalized) {
    codec = new_entry(codec);
  }
  zx_set(cache, slot, codec);
  return codec;
}

static Value set_registry_attribute(Value error, Value args) {
  Value key = zx_get(args, 0), value = zx_get(args, 1);
  if (zx_equal(key, "args")) {
    value = py_tuple_from_array(py_to_array(value));
  }
  zx_set(error, key, value);
  return zx_null();
}

static Value new_registry_error(Value context, Value args) {
  Value kw;
  py_split_args(args, &kw);
  if (!py_absent(kw) && zx_length(zxv_keys(kw))) {
    py_throw("TypeError", "CodecRegistryError() takes no keyword arguments");
  }
  Value type = zx_get(context, 0);
  Value error = zxv_invoke_values(zx_get(type, "__base__"), args);
  zx_set(error, "$type", type);
  zx_set(error, "kind", "CodecRegistryError");
  zx_set(error, "__setattr__", zxv_bind(set_registry_attribute, error));
  return error;
}

static void zx_module_init(void) {
  zxv_declared_public();
  Value types = zxv_import("ziran/python/exceptions.c", "types");
  Value context = zx_array(), type = zxv_bind(new_registry_error, context);
  zx_set(context, 0, type);
  zx_set(type, "kind", "CodecRegistryError");
  zx_set(type, "__name__", "CodecRegistryError");
  zx_set(type, "__module__", "encodings");
  zx_set(type, "__base__", zx_get(types, "LookupError"));
  zx_set(type, "__bases__",
         py_tuple_from_array(
             zx_list(zx_get(types, "LookupError"), zx_get(types, "SystemError"))));
  zxv_export("CodecRegistryError", type);
  zxv_export("utf_8", utf8_module());
  zxv_export("normalize_encoding", zxv_bind(normalize, zx_null()));
  Value dictionary = zx_get(zxv_import("./codecs.c", "lookup"), "$aliases");
  zxv_export("aliases",
             zx_props("__name__", "encodings.aliases", "aliases", dictionary));
  zxv_export("search_function", zxv_bind(search, zx_list(zx_object(), dictionary)));
}
