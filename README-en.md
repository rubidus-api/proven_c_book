[한국어](README.md) | **English** — **Proven C Book v0.121.0** — [Pages](https://rubidus-api.github.io/proven_c_book/) — [PDF(en)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-en.pdf) · [PDF(ko)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-ko.pdf) · [HTML.zip(en)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-en-html.zip) · [HTML.zip(ko)](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-ko-html.zip) · [Web(en)](https://rubidus-api.github.io/proven_c_book/en/) · [웹(ko)](https://rubidus-api.github.io/proven_c_book/ko/)

# Proven C Book — An Introduction to Modern C with the Proven C Library

<img src="docs/assets/icon.svg" alt="Proven C Book icon" width="128" height="128" align="right"> **Learn how C works, then use that understanding to design C programs.**
For a first-time programmer, the book builds a foundation in the machine and the
language. For readers who have finished an introductory text, it connects that
foundation to memory management, error handling, libraries and project structure.
The aim is that a reader who follows from the front can write small programs alone.

> You have learned pointers and structs. Who keeps track of string lengths now?
> Who frees the memory? When a function fails, what happens to the original data?
>
> This book develops the principles needed to answer those questions. Using C23
> throughout, it connects machine representations to C's rules, then uses the
> [proven C library](https://github.com/rubidus-api/proven_c_lib) and comparative
> examples to show **how those rules inform program design**.

- **Current edition**: v0.121.0 — **draft**
- **Download the PDF** — [English PDF](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-en.pdf) · [Korean PDF](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-ko.pdf) (GitHub release)
- **HTML edition (zip)** — [English](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-en-html.zip) · [Korean](https://github.com/rubidus-api/proven_c_book/releases/download/v0.121.0/proven_c_book-v0.121.0-ko-html.zip) (web edition, fonts, licences; unzip and open `en/book/index.html` or `ko/book/index.html`)
- **Read on the web** — [English](https://rubidus-api.github.io/proven_c_book/en/) · [한국어](https://rubidus-api.github.io/proven_c_book/ko/)
- **Style specimen** — every device the book uses, gathered in one place, with each
  element labelled by its own name (CSS selector on the web, function name in the
  typeset edition). Updated with the web edition at each release:
  [web](https://rubidus-api.github.io/proven_c_book/ko/book/style-specimen.html) ·
  [PDF](https://rubidus-api.github.io/proven_c_book/ko/book/style-specimen.pdf)
- 17 parts, 137 chapters, appendices A–R and an index — 2,055 pages in English, 1,912 in Korean
- The change log lives in [CHANGELOG.md](CHANGELOG.md).

## Background

C, and the computers it runs on, have changed a great deal over the past decades. After C99 the standard went through C11, C17 and C23, gaining tools such as `bool`, `nullptr` and overflow-checked arithmetic in `<stdckdint.h>`; machines gained multi-level caches and multiple cores, and the demand for safety grew. Yet a good number of books still teach C99 or earlier standards and conventions. A textbook built on the current standard and today's machines seemed worth writing.

The step after the introduction is hard too. There are many introductions to C, but finishing one leaves the reader with no clear next step. The fields where C is used most (operating systems, databases, cryptographic and compression algorithms, embedded systems) demand long experience and deep knowledge, and an introductory book alone does not get a reader through the door. Even the small GUI or web program a reader might want to try next is hard in C. The standard library has no windows and no networking, so outside libraries must be learned first; and because the language has almost no safety checks, the same string, memory and error-handling code is written by hand again and again. On the web, where input cannot be trusted, a small mistake in that code becomes a security hole. Some readers move to another language at this point; some give up programming altogether.

The Proven C Book is a C textbook for readers learning C for the first time and for readers who have finished an introductory book. It takes the current standard, C23 (ISO/IEC 9899:2024), as its default, builds a solid foundation, and carries on to writing real programs and organizing projects: building one small tool in plain C from start to finish, solving the same problem with three designs and comparing them, and splitting a program into files and testing it. It is not a field-specific guide to finishing a GUI or web application; it lays the foundation such programs stand on: memory management, error handling, building and testing.

One aim runs through the whole book: to give readers the footing to use C more safely, to state their intent clearly in code, and to draw the line between safety and performance for themselves. The proven C library, introduced in the later part of the book (Part XVI), starts from the same aim. It carries conventions that recent systems languages have established into C23, adopting C23 wholeheartedly to do so: allocators passed explicitly, strings and views that carry their length, errors returned as values, and checked integer arithmetic. That shared aim is why the two appear in one book. The conventions apply equally to code that does not use proven.

## Beyond the first C textbook

Knowing the syntax leaves practical decisions to make. Should a full buffer reject
input or grow? How long is a returned pointer valid? When a program spans several
files, what should its interfaces expose and what should stay private?

The book connects **machine representations, C types and lifetimes, errors and
contracts, and library and project design**. A contract here means a function's
input conditions, its result and its promises when it fails.

| A question after the basics | What the book covers |
| --- | --- |
| Who allocates memory, and who frees it? | Lifetimes, ownership, allocators and arenas that group allocations with a shared lifetime |
| How do strings and arrays keep track of their size? | Length and capacity, views that refer to data without copying it, and containers |
| What remains when a function fails? | Returning errors as values and preserving the original state on failure |
| What changes when the same problem is designed differently? | [Three small JSON implementations](https://rubidus-api.github.io/proven_c_book/en/book/proven-json.html): plain C, proven, and an explicit stack for nesting |
| How do separate files become a maintainable project? | [Builds and tests](https://rubidus-api.github.io/proven_c_book/en/book/build-test.html): headers, dependencies, public and internal boundaries, and regression tests |

For readers who want to keep developing in C, these connections provide a next
step. C++ is a separate language to choose according to a project's needs and
tools, not a required next stage of learning C. This book explores how to design
memory management, error handling and modules within C.

## Who it is for, and how to read it

- **New to programming:** read from the beginning. From [Hello, world](https://rubidus-api.github.io/proven_c_book/en/book/hello.html) in Part III on, type the examples in
  as you read. Once you know the syntax and memory, Part IX, [Writing programs](https://rubidus-api.github.io/proven_c_book/en/book/count-change.html), teaches you to turn
  a problem into code, and you finish one small program.
- **Finished a first C book:** revisit pointers, lifetimes and conversions, then
  move to [the plain-C `sumcsv` project](https://rubidus-api.github.io/proven_c_book/en/book/sumcsv-spec.html), library design in Part XVI and [project structure](https://rubidus-api.github.io/proven_c_book/en/book/build-test.html).
  Each chapter states its prerequisites.
- **Already using C:** look up a rule or a design choice you want to understand
  better. If you do not know what to look for, start from [Finding by task and by symptom](https://rubidus-api.github.io/proven_c_book/en/book/apx-find.html) (appendix R). The dependency map and glossary help you find the background you need.

Every chapter opens with prerequisites, a look back, learning goals and the
questions it will answer. Explanations are interspersed with questions and answers,
common misconceptions, real cases and counter-examples, so readers see both the
conditions of a rule and what changes when those conditions are broken.

**Each part has exercises, with answers at the end of the book.** There are 757 in all --- 271 concept, 298 applied and
188 write; 285 ★, 356 ★★ and 116 ★★★ --- and each part ends with "Mixed practice", which does not name the chapter. The
reference answers to the write problems are built and run examples in `examples-en/exercises/`. Readers who prefer to
start with code can begin at Part III with Hello, world, and come back to the background in Parts I and II later. If you already
know the syntax, try Part IX, Writing programs.

## Design habits illustrated with proven

Part XVI uses the [proven C library](https://github.com/rubidus-api/proven_c_lib) to
show how recurring C problems can be handled through a common API. The library's
backbone is five ideas.

- **Allocators passed explicitly.** Only functions that take memory receive an
  allocator. The heap, an arena, a pool or a fixed buffer can be swapped in, and a
  failing allocator tests the out-of-memory paths.
- **Strings and views that carry their length.** Pointer and length travel as one
  value, and owned strings and borrowed views are different types. Slicing and
  appending check bounds.
- **Errors returned as values.** Instead of `errno`, functions return an error code
  or an `{err, value}` bundle, and `[[nodiscard]]` makes the compiler report a
  discarded result.
- **Checked integer arithmetic.** Size and index calculations go through C23's
  `ckd_add` family (or compiler built-ins), returning an error instead of a wrapped
  value.
- **A wholehearted adoption of C23.** It stands on attributes and `<stdckdint.h>`,
  and stops rather than builds on a compiler that cannot check for overflow.

On top of these five, the part separates failure policies in the API (refuse,
truncate or grow at fixed capacity), and the JSON examples write the same problem in
plain C side by side, showing how bounds checks, error handling and copying change
and which lifetime obligations take their place.

These habits also apply to code that does not use proven. The aim is to help readers
define the contracts of their own functions and data structures, beyond learning
one library's API.

proven cannot prevent every lifetime violation or use of the wrong allocator.
The verification scope of the bundled snapshot and considerations for adoption
are covered in [the introduction to proven](https://rubidus-api.github.io/proven_c_book/en/book/proven-start.html) and
[the library's boundaries](https://rubidus-api.github.io/proven_c_book/en/book/proven-edges.html).

## What is inside

| Parts | What it does | Chapters like these |
| --- | --- | --- |
| I–II | How a computer is actually built | The ladder of registers and caches / IEEE 754 as a contract / Characters and text — scars inside the standard |
| III–IV | The first program and a minimal toolbox | Hello world / The landscape of working C compilers |
| V–VI | Declarations, values, control flow | **The map of types — how the standard divides them** / Implicit conversions — promotion and the usual arithmetic conversions / Loops and invariants |
| VII | **Memory** | Pointers / Null — the three siblings handled properly / The rules of pointers: alignment and provenance / Multidimensional arrays / Lifetime and storage duration |
| VIII | The shape of data | Structs / Unions and representation / Data layout |
| IX | **Writing programs: from a problem to code** | Counting out change / Doing it again / Splitting the work / Finishing one, and what to do when stuck / Flags and menus / A machine that reads one line / Keep together what travels together |
| X | **Building with pointers and structs** | Stacks and queues / Linked lists / Trees / Heaps / Hash tables |
| XI | The deep corners | Floating point as approximation / **Undefined behaviour** / Governing memory |
| XII | Composition | **The world of names — four name spaces and three axes** / **Handling name collisions — from prefixes to `namespace`** / The preprocessor and translation phases / Functions as values / Workshop — splitting into files |
| XIII | **Object orientation imitated in C** | Building the table --- polymorphism and inheritance / Dynamic virtual tables --- building, sealing and looking up / The cost of an indirect call --- measuring, reducing, guarding / Objects built in C --- systems and papers |
| XIV | **The standard library, closely read** | Streams in practice / Signals / Non-local jumps / Locales (two chapters) / Wide characters (two chapters) / Unicode in practice / Inside the allocator |
| XV | **Building one program in plain C: `sumcsv`** | From a request to a specification / Parser and boundary policies / Summing without overflow / I/O boundaries / Splitting files, Makefile, golden and regression tests / Friction when requirements grow |
| XVI | **Library design with proven** | Five bugs still shipping after 50 years / Errors are values / Allocation is a parameter / Writing it three ways — a small JSON reader |
| XVII | Continuing into practice | C in practice / Builds and tests — the structure of a shared project / How the work gets done / The embedded toolbox / Modern C, gathered up |

The eighteen appendices include reference material on operators, `printf`/`scanf`
formats, implicit conversions, further reading and the C grammar in EBNF, plus
a standard-library reference and a C23 summary. The hardware-oriented group covers
reading dumps, executable formats, C without an OS, booting, interconnects, disk
layout, measurements and memory-management hardware. The last one **finds the chapter
from what you want to do, or from the error message on the screen**.

## What makes it different

- **Output comes from the examples.** All 500 listings have their execution output
  captured by verification scripts. The book records full verification under GCC 14
  and cross-checks under Clang 22.1, with reasons for the 5 cross-check skips in
  [the skip list](docs/example-cross-skip.tsv).
- **Standard rules and measurements are distinguished.** Code demonstrates the
  effects of optimization levels and the cost of memory access, with the measured
  environment identified. The book explains why an observation on one machine is
  not a promise made by every C implementation.
- **C23 is the default.** `bool`, `nullptr`, `[[noreturn]]` and
  `<stdckdint.h>` are introduced where they are useful, alongside comparisons with
  established practices in existing code.
- **Two editions, published together.** Korean and English, with the listings
  split per edition too (the English edition uses `examples-en/`, where comments
  and printed output are in English). Both trees are verified in full on every
  build.
- **Written with AI as an assisting tool.** The author decided and reviewed the
  structure, policies and contents. Executable examples and printed code fragments
  have separate checks; the author is responsible for the prose's accuracy and for
  correcting errors.

> **What that verification covers.** It reaches exactly this far: *the examples
> build and run in this environment, and the output on the page came from that
> run* (x86-64 Linux, all of them under GCC 14.2, cross-checked with Clang 22.1
> where 7 are skipped). It is not an audit of the book's prose against the
> standard, not a security audit, and not validation by large-scale real use.
> The prose is grounded separately, in clauses of the standard and primary
> sources; the verified scope and the limits of the bundled proven library are
> discussed in the introduction and boundaries chapters linked above.

## The structure of the book

One picture shows how the parts, chapters and sections are laid out and lean on each other. It is
*generated from the manuscript* (the part layout in `book/registry.typ`, each chapter's "What to know
first", and each chapter's sections) and regenerated when the manuscript changes.

[![The structure of the book](docs/structure-map-en.svg)](docs/structure-map-en.svg)

- One row per part, one box per chapter --- its number, a short title, and how many sections it has.
- The twelve dark boxes are the *pillars* other chapters most often lean on in "What to know first". When stuck, go back to these.
- The arcs on the left gather, for each pair of parts, the declarations by which a later part's chapters lean on an earlier part's (3 or more; thicker is more).
- As tables --- [dependencies by chapter](docs/DEPENDENCIES-en.md) · [한국어](docs/DEPENDENCIES.md),
  [the section map](docs/SECTIONS.md) (forward references, difficulty, kind and size by section), [the Korean–English glossary](docs/TERMS.md)
- To regenerate --- `python3 scripts/make-structure-map.py`, `scripts/make-depgraph.py`, `scripts/section-map.py`

## Running the listings yourself

Every listing in the book is in this repository and can be built and run in one
go.

```sh
scripts/verify-examples.sh              # build + run + capture output, Korean tree
scripts/verify-examples.sh examples-en  # the English tree
CC=clang scripts/verify-examples.sh     # cross-check with another compiler
```

- A C23 compiler is required. What was actually measured is GCC 14.2 (all pass) and
  Clang 22.1 (5 skipped); older versions were not tested, so nothing is promised for them.
- Listings that `#include <proven...>` build `vendor/proven` alongside them
  automatically.

> The manuscript (Typst sources) and the typesetting scripts are not published.
> The `scripts/` directory here holds only the verification and checking tools.
> This repository carries the listing code and the book's documents; the
> finished book ships as release files (PDF, HTML zip) and on GitHub Pages (web).

## Layout

```
docs/        The book's documents and check data (dependency graph, section map, terms, measured values, baselines); the web edition is on the gh-pages branch
examples/    Executable examples, including demonstrations with several files
examples-en/ The same listings in English (comments, strings, output)
scripts/     Listing verification scripts
vendor/      A snapshot of the proven library (for linking the listings)
```

## Questions and feedback

Ask about the content on the [Q&A board (Discussions)](https://github.com/rubidus-api/proven_c_book/discussions/categories/q-a),
or report an incorrect explanation or typo in an [issue](https://github.com/rubidus-api/proven_c_book/issues).
Please also say where you got stuck while reading or writing a program. It need not be a mistake in the book; knowing
which section you stopped at is enough to help the next edition. There is an issue form for it ("Where I got stuck"),
and if you have no account, the mail address below works too.
Korean and English are both welcome. The author responds as time allows and
keeps a record of answers and corrections.

## Copyright and license

- **The text** (the generated PDF and HTML): **CC BY-NC-SA 4.0** —
  [LICENSE](LICENSE) in this repository is authoritative. You may share and
  adapt it with attribution, but not commercially, and adaptations must carry
  the same licence.
- **The listing code** (`examples/`, `examples-en/`, `scripts/`): **MIT** —
  [LICENSE-CODE](LICENSE-CODE). Code learned from the book may be reused without
  restriction.
- `vendor/proven/`: under the licence of the original work.

Details are in [LICENSE-NOTICE.md](LICENSE-NOTICE.md).

---

This is a draft, so errors remain. Wrong statements, listings that do not run and
typos are welcome as issues, and gratefully fixed. Contact: rubidus@gmail.com.
