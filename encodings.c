#include "../python/py_common.h"
#include <zx.h>

/* Collapse punctuation between words. Dots are part of package names. */
static Value normalize(Value unused, Value args) {
  (void)unused;
  Value input = zx_get(args, 0);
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
        zx_method(result, "push", "_");
      }
      zx_method(result, "push", zxv_char(c));
      separator = 0;
    } else {
      separator = 1;
    }
  }
  return zx_method(result, "join", "");
}

static void zx_module_init(void) {
  zxv_export("normalize_encoding", zxv_bind(normalize, zx_null()),
             "(encoding: string | Uint8Array) => string");
}
