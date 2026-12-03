# AardvarkManifest

C++17 JSON parser and writer for manifests, settings, and transaction journals. It
validates UTF-8, rejects duplicate object keys, supports exact 64-bit integers,
and bounds input nesting. The caller owns the document size and schema limits.

Requires CMake 3.15 and a C++17 compiler. Add this directory with
`add_subdirectory` and link `AardvarkManifest::Json`.

```cpp
#include <aardvark_manifest/json.h>

auto manifest = aardvark::manifest::Value::parse(text);
auto version = manifest.at("version").get<std::string>();
auto pretty = manifest.dump(2);
```

Enable `AARDVARK_MANIFEST_TESTS` for the standalone parser checks. MIT licensed.

The Windows launcher passes the same limit of 32 nested arrays or objects to
`Value::parse(text, limit)` and `manifest.dump(indent, limit)`.
