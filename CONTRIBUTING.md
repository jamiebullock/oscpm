# Contributing

## Branches

- `develop` is the integration branch. Every pull request targets it, and it is always buildable.
- `main` holds releases. It is only ever fast-forwarded to a commit on `develop`, so every commit on `main` is also on `develop`.
- A change starts on a branch from `develop` named `<type>/<short-description>` (`feat/`, `fix/`, `perf/`, `docs/`, `ci/`, `chore/`) and is squash-merged by a pull request. A branch is merged once. Further work starts a new branch from `develop`.

## Commits and pull requests

- Commit subjects and pull request titles use Conventional Commit prefixes: `feat:`, `fix:`, `perf:`, `docs:`, `refactor:`, `test:`, `ci:`, `chore:`. The pull request title becomes the commit subject on `develop`.
- A pull request fills every section of the template. The Summary opens with "This PR" and a verb in lower case, and Changes is one bullet per change.
- `CHANGELOG.md` and `VERSION` are changed by the pull request that makes a release, the changelog by the rules under [Changelog](#changelog). No other pull request changes them.
- Before pushing, build and test locally with the format check on:

  ```sh
  cmake --preset release && cmake --build --preset release && ctest --preset release
  ```

## Building

The presets are:
- `debug` and `release`, which use Ninja
- `windows`, which uses Visual Studio 2022
- `bench`, which is `release` with the benchmarks
- `mutation`, which is `release` with the tests compiled under clang-18 with the [Mull](https://github.com/mull-project/mull) plugin. Its build runs them once per mutant, and it needs Mull for LLVM 18 on Linux

| Option | Default | Effect |
| --- | --- | --- |
| `BUILD_TESTING` | `ON` | builds the tests and fetches doctest. With `OFF` the tests are not built and CTest has none to run. Ignored when oscpm is a subproject, which never builds the tests |
| `OSCPM_BUILD_EXAMPLES` | `ON` at the top level, `OFF` as a subproject | builds the example and fetches oscpp |
| `OSCPM_CHECK_FORMAT` | `OFF` | fails the build on a clang-format violation, and adds the `format` target that rewrites the sources. The `debug`, `release` and `bench` presets set it. Needs clang-format 22.1.0, which `pip install clang-format==22.1.0` installs |
| `OSCPM_BUILD_BENCHMARKS` | `OFF` | builds the benchmarks and fetches Google Benchmark; the `bench` preset sets it |
| `OSCPM_BUILD_FUZZERS` | `OFF` | builds two libFuzzer targets under AddressSanitizer and UndefinedBehaviorSanitizer: one for the matcher, seeded from the corpus, and one that compares address spaces with a `std::map`. Needs an LLVM clang |
| `OSCPM_SANITIZE` | `OFF` | builds the tests under the same sanitizers |
| `OSCPM_MULL_PLUGIN` | empty | the Mull IR plugin to compile the tests with; adds the `mutation` target, which fails when the mutation score is below `OSCPM_MUTATION_THRESHOLD`. The `mutation` preset sets it |

## Benchmark gate

On a pull request, CI counts the instructions per iteration of every benchmark under Cachegrind for the change and for `develop`, and fails when a benchmark rises by more than 2% and 4 instructions. A change that accepts such a rise names the benchmark and its new ceiling, in instructions per iteration as the job's summary reports them, in `bench/accepted.json`. For a benchmark with an entry, the check:

- passes while the benchmark stays at or below the ceiling
- fails when a rise past the threshold takes it above the ceiling
- reports the entry once it covers no rise past the threshold against `develop`, which is the case after the change has merged, so that the entry can be removed

## Changelog

`CHANGELOG.md` records what each release changes for someone who uses the library. Its entries are written in the pull request that makes the release. The format is [Common Changelog](https://common-changelog.org):

- A release is a `## [X.Y.Z] - YYYY-MM-DD` heading, newest first, with a compare link at the foot of the file.
- Under the heading come `###` sections from Changed, Added, Removed and Fixed, in that order. A release may carry one notice, a single line in italics directly under its heading, and has no other introductory text.
- An entry is one line: a phrase of at most 20 words with no closing full stop.
- An entry opens with a verb in the imperative, such as Add, Change, Fix or Remove. The verbs that the check accepts are listed under [Changelog format](https://github.com/jamiebullock/vale-style#changelog-format) in the vale-style README.
- An entry ends with a link to its pull request, in parentheses: `([#123](https://github.com/jamiebullock/oscpm/pull/123))`.
- A change that can stop a caller's code compiling or alter a result it had opens with `**Breaking:**` and a lower-case verb, and comes first in its section: a removal, a rename, a changed signature, a changed match.
- An entry says what changed for the user. The reason, the mechanism and the measurements are in the pull request.
- Record only what a user can observe: the API, behaviour, results, speed and memory use, the build and install, the licence. Leave out CI, tests, tooling, documentation and refactoring.
- List a new type or function by name. Its contract is documented in the header.
- Fixed holds crashes, memory errors and build failures. A fix that changes what a call returned when it already worked goes under Changed and opens with `**Breaking:**`.
- A deprecation goes under Changed and opens with Deprecate.
- Correct or narrow an entry that is inaccurate. Do not add exceptions and qualifications to it.

An entry that explains the mechanism and the measurements:

```
- Speed up `Pattern::parse` and `Address::parse`, which validate eight bytes at a time. A word holding only plain bytes is accepted with word-wide bit tests, and any other word is checked byte by byte. On Apple M4 with AppleClang 21, `Pattern::parse` takes 0.55x of its previous time.
```

The same change as it belongs in the file:

```
- Speed up `Pattern::parse`, `Address::parse` and `match` ([#77](https://github.com/jamiebullock/oscpm/pull/77))
```

An entry that restates the header:

```
- Add `AddressSpace::find`, which returns a pointer to the value registered under an address, or null when there is none. The pointer is valid until the next `add` or `remove`.
```

The same change as it belongs in the file:

```
- Add `AddressSpace::find` ([#37](https://github.com/jamiebullock/oscpm/pull/37))
```

The `check-prose` target tests the rules that a script can test, and CI runs it on every pull request.

## Prose checks

[Vale](https://vale.sh) checks the prose in the tree: the Markdown files, the changelog, the comments in the sources and the licence headers. The rules come from the [vale-style](https://github.com/jamiebullock/vale-style) package, at the release that `.vale.ini` names, and the package's README describes them. `.vale.ini` adds the project's own settings to them:

- `.vale/styles/config/vocabularies/oscpm/accept.txt` holds the names and terms that the dictionary does not. Add a word there when Vale reports a correct spelling.
- `.vale/styles/oscpm/` holds the rules that apply to this project only.

The `check-prose` target downloads the package and checks every tracked file that `.vale.ini` has rules for:

```sh
cmake --build --preset release --target check-prose
```

An error fails the check, and CI rejects a pull request that it fails on. A warning is reported and does not fail it. CI runs Vale 3.26.0. `cmake -DVALE=<path> -P cmake/CheckProse.cmake` runs the check with a chosen binary.

CI also checks the title and the description of a pull request: the title with ` (#<number>)` appended as the subject of a commit message, and the description against the template. To run the same check before opening the pull request, write the title and ` (#<number>)` to a file named `COMMIT_EDITMSG` (before the number exists, use ` (#000)`) and the description to a file named `PR_BODY.md`, both outside the working tree. Then, from the repository root, run `vale sync` and pass the two paths to `vale`.

## Releases

`VERSION` holds the version, one line of the form `X.Y.Z`. On `main` it is the newest release in `CHANGELOG.md`. On `develop` it is the release in development, which may be ahead of the newest release in the changelog and is never behind it. A test checks that it is not behind. The release pull request chooses the version by [Semantic Versioning](https://semver.org/): while the major is 0, a release that can break a caller's code moves the minor.

To make a release:

1. On `develop`, merge a pull request that adds the release to `CHANGELOG.md` (its heading with the version and the date, its entries and its compare link) and sets `VERSION` to that version, unless it is that version already. `cmake -DRELEASE=ON -P cmake/CheckVersion.cmake` passes once the two agree.
2. Fast-forward `main` to `develop`:

   ```sh
   git push origin develop:main
   ```

   A pull request from `develop` to `main` is not a substitute: the repository squash-merges pull requests, and a squash would put a commit on `main` that `develop` does not have.
3. `.github/workflows/tag-on-main.yml` runs the same check, tags the new tip of `main` `vX.Y.Z` and publishes the release's section of the changelog as a GitHub Release. It fails when `VERSION` differs from the newest release in the changelog, or when the tag already exists on another commit, which means `VERSION` was not raised. Every push to `main` is a release.
4. Pin [oscpm-bench](https://github.com/jamiebullock/oscpm-bench) to the new tag, run its `report.py`, and replace the desktop comparison in `PERFORMANCE.md` with its output by a pull request on `develop`. The same pull request updates the figures in the README's Performance summary that the new tables change.
