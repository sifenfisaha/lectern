# Build a core module

A core module is one directory under `src/core/`. It has a public header that states its
contract, an implementation, and tests. Modules depend only on `base` (shared data types) and
`pdf` (the PDF engine wrapper), never on each other and never on the app.

## Layout

```
src/core/<module>/
	CMakeLists.txt      one lectern_add_module() call
	<name>.h            the contract, already written
	*.cpp, *_p.h        your implementation and private headers
	tests/tst_*.cpp     QtTest files, one executable each
```

A minimal `CMakeLists.txt`:

```cmake
lectern_add_module(search
	SOURCES search.h search.cpp
	DEPS lectern_base
	TESTS tests/tst_search.cpp
)
```

Add `lectern_pdf` to `DEPS` only when the module or its tests open PDF files. Find other
libraries with `find_package` or `pkg_check_modules` inside the module's own `CMakeLists.txt`.

## Build and test one module alone

Use a build directory of your own, named after the module. Two builds in one directory corrupt
each other.

```sh
cmake -S . -B build-<module> -G Ninja -DLECTERN_ONLY=<module>
cmake --build build-<module> -j4
ctest --test-dir build-<module> --output-on-failure
```

`LECTERN_ONLY` takes a semicolon-separated list when you own two modules. Keep `-j4`: several
builds share this machine and it has little free memory.

## Rules

1. Change files only inside your module's directory. You may also add test data under
   `tests/fixtures/<module>/`. Do not edit `base`, `pdf`, another module, the root
   `CMakeLists.txt`, or `cmake/`.
2. Keep every declaration in the contract header. Add private members, helper functions, and
   private headers as you need. If a declaration is wrong or cannot be implemented, make the
   smallest change that works and say so at the top of your report.
3. Use only what is installed: Qt 6.12, Poppler 26.11, Tesseract 5.5, Lua 5.5, qpdf 12, SQLite,
   OpenSSL, NSS and its tools. Download nothing. Install nothing. Never use `sudo`.
4. Do not run `git commit`, `git add`, or any command that changes the repository history.
5. Write files only inside the repository or a temporary directory. Never touch files in the
   user's home directory outside this repository.
6. Do not build or link anything from `third_party/pico`.

## Code

- C++23 with Qt types at the boundary. Report failure with `std::expected`, not exceptions.
- Page geometry is in PDF points from the top-left corner, y pointing down. See
  `src/core/base/types.h`.
- Choose the data shape before writing logic. Prefer one table, state machine, or typed model
  over conditionals spread across functions.
- Validate input where it enters the module. Inside, trust your own types.
- A comment explains a decision that the code cannot show. Do not narrate the code.
- Compile without warnings under `-Wall -Wextra -Wpedantic`.

## Tests

- Test through the public header only. A test must fail when the behaviour breaks and keep
  passing when only the internals change.
- Derive each expected value from the requirement, not from the code under test.
- Cover every public function, the empty input, and the error paths.
- Use the PDFs in `tests/fixtures/` through the `LECTERN_FIXTURES_DIR` macro. `src/gen.py` in
  that directory shows what text each fixture contains. Copy a fixture to a `QTemporaryDir`
  before you write to it.
- Keep tests deterministic and fast: no sleeps longer than needed, no network, no fixed
  temporary paths.

## Report

End with one of `PASS`, `ISSUES`, or `BLOCKED`, then:

- the last lines of your `ctest` output, with the pass and fail counts,
- the files you created,
- every change to a contract header and why,
- what you could not verify on this machine and what would verify it.

Report every problem you can prove, not only the first.
