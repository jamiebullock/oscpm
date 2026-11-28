# Security Policy

## Supported Versions

Fixes go to the latest release. oscpm is before 1.0 and keeps one line of development.

## Reporting a Vulnerability

Report privately through GitHub: use "Report a vulnerability" under the repository's [Security tab](https://github.com/jamiebullock/oscpm/security/advisories/new). Do not open a public issue.

A report includes:
- the oscpm version or commit
- the compiler and platform
- the input, or a small program, that shows the fault

Reports in scope:
- an out-of-bounds or use-after-free memory access
- undefined behaviour
- a crash, abort or exception on input that the [Guarantees](README.md#guarantees) section says is handled
- a pattern or address whose matching time exceeds the bounds the Guarantees section states

Documented behaviour is not a vulnerability: the `std::abort` calls the Guarantees section lists, including the `Address` and `Pattern` constructors on malformed text and the assertions in a build without `NDEBUG`.
