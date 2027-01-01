# reflex.cli

> **command-line interfaces for C++26**, powered by static reflection.

Define your CLI as an annotated struct, or as an annotated function.  `reflex.cli`
derives the parser, help text, and shell completions automatically.

No code generation, no macros, no registration calls.

---

## Quick start

```cpp
import reflex.cli;
using namespace reflex;

struct [[= cli::command{"Simple echo command."}]] echo
{
  [[= cli::argument{"Message to print."}]]
  std::string message;

  [[= cli::option{"-p,--prefix", "Prefix."}]]
  std::string prefix;

  [[= cli::option{"-r,--repeat", "Repeat count."}.counter()]]
  int repeat = 1;

  int operator()() const
  {
    for(auto _ : std::views::iota(0, repeat))
    {
      if(!prefix.empty())
        std::print("{}: ", prefix);
      std::println("{}", message);
    }
    return 0;
  }
};

int main(int argc, const char** argv)
{
  return cli::run(echo{}, argc, argv);
}
```

```
$ echo --help
USAGE: echo [OPTIONS...] ARGUMENTS...

Simple echo command.

OPTIONS:
  --help                Print this message and exit.
  --install-completion  Install shell completion.
  --show-completion     Show shell completion.
  -p/--prefix           Prefix.
  -r/--repeat           Repeat count.

ARGUMENTS:
  message          Message to print.
```

---

## Functions and callables

A command can be a plain function instead of a struct.  Annotate the parameters
rather than the members and pass the function's reflection to `cli::run`.

```cpp
[[= cli::command{"Simple echo command."}]]
int echo(
    [[= cli::argument{"Message to print."}]] std::string message,
    [[= cli::option{"-p,--prefix", "Prefix."}]] std::string prefix,
    [[= cli::option{"-r,--repeat", "Repeat count."}]] int repeat)
{
  for(auto _ : std::views::iota(0, std::max(repeat, 1)))
  {
    if(!prefix.empty())
      std::print("{}: ", prefix);
    std::println("{}", message);
  }
  return 0;
}

int main(int argc, const char** argv)
{
  return cli::run<^^echo>(argc, argv);
}
```

The help text, the parsing and the completions are the same as for a struct: the
parameters are described as the members of a synthesized aggregate and the
ordinary parser runs on that.

A lambda or a function object works the same way, named through the variable or
the type that holds it.  A capturing lambda keeps its captures, and a function
object type is default constructed.

```cpp
[[= cli::command{"Print a line of stars."}]]
constexpr auto stars = []([[= cli::argument{"How many."}]] int count) { … };

cli::run<^^stars>(argc, argv);
```

### What a function command cannot do

| Refused | Why, and what to write instead |
|---|---|
| a defaulted parameter | there is nowhere to keep the default. Use `std::optional<T>` |
| a reference parameter | a command line has nothing to bind it to |
| a sub-command parameter | a function is a leaf, use a nested struct for an interior command |
| a generic lambda | a templated call operator has no parameter types to read |
| a return type that is neither `void` nor convertible to `int` | what a command returns is what the process returns |

---

## Annotations

### `cli::command`

Marks a struct as a (sub)command and provides its help text.  It marks a
function, a lambda variable or a function object type the same way.

```cpp
struct [[= cli::command{"Does something useful."}]] my_cmd { … };

[[= cli::command{"Does something useful."}]] int my_cmd(…);
```

### `cli::argument`

A positional argument.  The member type drives parsing.
Use `std::optional<T>` to make it optional.  Use `std::vector<T>` for
a repeated/variadic argument (must be last).

```cpp
[[= cli::argument{"Input file."}]] std::string input;
[[= cli::argument{"Extra files."}]] std::vector<std::string> extras;
[[= cli::argument{"Optional tag."}]] std::optional<std::string> tag;
```

### `cli::option`

A named switch.  The `switches` string uses `/` to separate the short and long
forms: `"-f/--flag"`.  If only a long option is needed write `"--flag"`.

| Modifier | Effect |
|---|---|
| `.flag()` | Maps to `bool`; presence sets it to `true` |
| `.counter()` | Maps to `int`/`std::optional<int>`; `-vvv` → `3` |
| `.default_text(x)` | Appends `(default: x)` to the option's help |
| `.deprecate(msg)` | Marks the option as going away: `[deprecated: msg]` in help, a warning when typed |

```cpp
[[= cli::option{"-v,--verbose", "Verbosity."}.counter()]] int verbose = 0;
[[= cli::option{"-q,--quiet",   "Suppress output."}.flag()]] bool quiet = false;
[[= cli::option{"-o,--output",  "Output file."}]] std::string output;
```

#### Stating a default

`.default_text` takes the words `--help` shows beside the option.  A sentence
states itself; a number prints as the shortest form that reads back the same
value; a `std::chrono` duration prints the way the option parser reads one —
a count and the unit's short word — so the words in the help can be typed
back verbatim:

```cpp
[[= cli::option{"-y,--timeout", "Time to wait."}
    .default_text(std::chrono::seconds{30})]] std::chrono::seconds timeout{30};
[[= cli::option{"-c,--backoff", "Retry delay."}
    .default_text(std::chrono::milliseconds{-250})]] std::chrono::milliseconds backoff{-250};
```

```
  -y, --timeout    Time to wait. (default: 30s)
  -c, --backoff    Retry delay. (default: -250ms)
```

The units a duration value accepts: `ns`, `us`, `ms`, `s`, `min`, `h`, `d`,
`w`, `mo`, `y`; a bare number is in the member's own units.  A period with no
word of its own — `std::chrono::duration<double, std::ratio<90>>`, say —
prints as a bare count, which reads back in the member's units and means the
same thing.  `cli::env` takes the same modifier and states its default the
same way.

### `cli::alias`

An alias is an extra switch on an **option's member** that stores a fixed value,
authored in the annotation, instead of parsing one from the command line.  It is
written beside the option it belongs to:

```cpp
[[
    = cli::option{"--log-level", "Log level."}.default_text(level::info),
    = cli::alias{"-v,--verbose", "Verbose logging.", level::debug},
    = cli::alias{"-q,--quiet",   "Only errors.",     level::err}
]] level log_level = level::info;
```

Typing `-v` (or `--verbose`) stores `level::debug` and consumes no value token —
it behaves like a flag that sets a chosen value rather than `true`.  The option's
own switch still parses a value normally.  An alias marks its option used, so it
suppresses the option's environment value the same way the option itself does.

A member with aliases is a single-choice selector, so its option and its aliases
are **mutually exclusive**: typing any two of them — `--log-level trace -v`, or
`-v -q` — is refused at the parse rather than resolved by order.  Repeating the
*same* switch (`--log-level 5 --log-level 7`) is an ordinary repeat and keeps the
usual last-wins behaviour.  This is the `if (verbose && quiet) fail()` cross-check
you would otherwise write by hand, now automatic.

The value may be an enumerator, a `bool`, an integer, or a floating-point value;
each is shown in the words `--help` uses — an enumerator by its name, and a float
rounded to the shortest form that reads back the same value (`2.0`, never `2`).

An alias of a `.flag()` option carries no value: a flag is a toggle, and its
presence *is* the value.  Such an alias is spelled with switches and help only,
its presence sets the flag, and its row prints the option's switch with no
value.  Passing a value to a flag's alias is a compile error.  (A `.counter()`
option shares the flag bit but is no toggle — its alias presets an authored
count, so it keeps its value.)

```cpp
[[
    = cli::option{"--noconfirm", "Bypass prompts."}.flag(),
    = cli::alias{"-y,--yes", "Assume yes."}
]] bool noconfirm = false;
```

```
  --noconfirm     Bypass prompts.
  -y, --yes       Assume yes. (alias: --noconfirm)
```

Each alias prints as its own row directly beneath its option, with the option's
switch and the value it stands for appended to the help:

```
  --log-level      Log level. (default: info)
  -v, --verbose    Verbose logging. (alias: --log-level debug)
  -q, --quiet      Only errors. (alias: --log-level err)
```

Shell completion offers an alias's switches alongside the option's own.

#### What an alias cannot do

| Refused | Why |
|---|---|
| an alias on a member that has no `cli::option` | an alias is an extra spelling of an option, so the option has to be there |
| an alias switch that repeats one of its option's switches | the parser could not tell the two apart, and one would never be reached |
| two aliases sharing one switch | same — one of the two could never be typed |
| an alias with no switch | an alias is something you type; with no switch there is nothing to type |
| an alias switch that does not start with `-` | a token without the dash goes to argument lookup, so that switch could never be reached |
| an alias value that does not convert to the member's type | the value it stores has to fit the member |
| an alias value that is not an enumerator, `bool`, integer or floating-point value | only these have words to print in help |
| a value on a `.flag()` option's alias | a flag is a toggle — its presence is the value, so the alias has none to carry |
| a `bool` alias on a non-`bool` member | the valueless alias spelling is a flag's toggle; an option that takes a value needs its value |

An alias stores an authored constant, so like a flag it carries no parsed value:
the option's `cli::validate`, if it has one, does not run on the alias path.

An alias is a word the user types, so one can be retired on its own with
`.deprecate()` — a switch going away while its option and its siblings stay.

### Names on the command line

An argument, a sub-command and an environment variable each take their name from
the member that declares it, converted to the case that form uses:

```cpp
[[= cli::argument{"Where to sync from."}]] std::string sync_from;   // sync-from

[[= cli::env{"", "Where to log."}]]
cli::env_var<std::string> log_file;                                // LOG_FILE
```

A `cli::option` is the exception.  Its switches are written out in the
annotation, so its member name never reaches the command line.

#### Reserved words

No member can be named `import`, so a word the language has taken is spelled in
the source with the `_cli_` mark.  The mark says *this identifier stands for the
word after it*, and is never part of the name the command line sees:

```cpp
struct [[= cli::command{"Module tool."}]] modules
{
  struct [[= cli::command{"Import a module."}]]
  {
    [[= cli::argument{"Module name."}]] std::string name;
    int operator()() const { … }
  } _cli_import;    // typed, listed and completed as: import

  [[= cli::argument{"What to print."}]] std::string _cli_template;
};
```

The mark comes off before the case conversion, so `_cli_sync_from` is
`sync-from` rather than `-cli-sync-from`, and `_cli_target` is `TARGET` rather
than `_CLI_TARGET`.  It works on a member function sub-command and on a
function's parameters the same way.

Two members that shed the mark into one name are refused at compile time, at the
later declaration: `sync` beside `_cli_sync` is two declarations and one command,
and the second could never be typed.  A member that is the mark alone, `_cli_`,
is refused for the same reason — it would name nothing.

### Sub-commands

Nest annotated structs as members.  Each nested struct becomes a sub-command.

```cpp
struct [[= cli::command{"Git-like tool."}]] git
{
  struct [[= cli::command{"Commit staged changes."}]]
  {
    [[= cli::argument{"Commit message."}]] std::string message;
    int operator()() const { … }
  } commit;

  struct [[= cli::command{"Push to remote."}]]
  {
    [[= cli::option{"-r,--remote", "Remote name."}]] std::string remote = "origin";
    int operator()() const { … }
  } push;
};
```

A sub-command may also be a **member function**, annotated the same way, with
its parameters annotated instead of a nested struct's members.  It is called on
the command that declares it, so the parent's options are simply in scope.

```cpp
struct [[= cli::command{"Git-like tool."}]] git
{
  [[= cli::option{"-v,--verbose", "Verbose output."}]] int verbose = 0;

  [[= cli::command{"Commit staged changes."}]]
  int commit([[= cli::argument{"Commit message."}]] std::string message)
  {
    if(verbose > 0)                       // the parent's option, no plumbing
      std::println("committing…");
    std::println("{}", message);
    return 0;
  }
};
```

With a nested struct the same access costs a back-reference member and its
initializer, `git& up;` and `commit{*this}`, on every sub-command that wants it.

Both kinds may be mixed in one command, and they appear in `--help` in
declaration order.

#### A member function sub-command is always a leaf

Its parameters become an aggregate, and an aggregate holds no sub-commands, so
`git remote add <name>` still needs a **nested struct** at the `remote` level.
Design the tree before choosing the form.  A parameter that would become a
sub-command is refused at compile time, not ignored.

| Refused | Why |
|---|---|
| a parameter that is itself a sub-command | a member function is a leaf, use a nested struct |
| a non-public member function | the parser reaches a sub-command from outside the command |
| two annotated overloads | they share one name, so only the first could be reached |
| a member whose name matches one already taken, `_cli_draw` beside `draw` | same, one of the two would never be typed |

A member function **template** cannot be a sub-command and cannot be diagnosed
either, so it is silently not one: `annotations_of` accepts a function but not a
function template and throws on one, so the annotation is unreachable.

#### Ordering

A parent's options are parsed before the descent, so they go before the
sub-command name.  This applies to nested structs and member functions alike.

```
git -v commit "msg"     # correct
git commit -v "msg"     # -v is not the parent's here
```

---

## Custom completers

Attach a completer function to any argument or option with `cli::complete`.
The function receives the current word prefix and returns a range of `cli::completion`.

```cpp
auto branch_completer(std::string_view current)
{
  static constexpr std::array branches{"main"sv, "develop"sv, "feature/foo"sv};
  return branches
       | std::views::filter([current](auto b){ return b.starts_with(current); })
       | std::views::transform([](auto b){
           return cli::completion<>{.value = std::string(b), .description = "branch"};
         });
}

struct [[= cli::command{"Manage branches."}]] branch_cmd
{
  [[= cli::argument{"Branch name."}, = cli::complete{^^branch_completer}]]
  std::string name;
  …
};
```

### Built-in path completers

```cpp
[[= cli::argument{"Any path."},    = cli::completers::path{}]]            std::string path;
[[= cli::argument{"A directory."}, = cli::completers::path<>::dirs{}]]    std::string dir;
[[= cli::argument{"Any file."},    = cli::completers::path<>::files{}]]   std::string file;
[[= cli::argument{"A JSON file."}, = cli::completers::path{"*.json"}]]    std::string cfg;
```

---

## Validation

Attach a validator to an argument or an option with `cli::validate`.  It runs
after the value parsed, on the parsed value, before the command is invoked.

```cpp
std::expected<void, std::string_view> port_ok(int port)
{
  if(port < 1024 or port > 65535)
    return std::unexpected("port must be between 1024 and 65535");
  return {};
}

struct [[= cli::command{"Serve requests."}]] serve
{
  [[= cli::option{"-p,--port", "Port to listen on."}, = cli::validate{^^port_ok}]]
  int port = 8080;
  …
};
```

```
$ serve --port 80
invalid value for option --port: 80 (port must be between 1024 and 65535)
```

A plain `bool` is accepted as shorthand, and `false` reports
`(failed validation)`.  An `std::optional<std::string>` answers in the other
polarity: an engaged optional *is* the error and carries the message, and
`std::nullopt` passes.  A custom result type is accepted when it is shaped
like one of these — `has_value()` with `error()` reads as an expected,
`has_value()` with `value()` as an optional, and a `bool` status with
`error()` carries text too.  The error text is copied into the report while
the check's result is still alive, so a `string_view` over a literal is as
good as a `std::string`.

A validator may also take the command before the value — `(cli, value)` — or
be a member of the command.  A repeated argument validates each element as it
is parsed.

A strong type can carry the validator itself, and every member of that type is
then validated without naming it again:

```cpp
struct port;                                                     // declared first,
std::expected<void, std::string_view> port_ok(port const&);      // so the annotation can name it

struct [[= cli::validate{^^port_ok}]] port { int value; };

[[= cli::argument{"Listen port."}]] port listen;   // validated as a port
```

A flag or a counter has no parsed value, so a validator on one is refused at
compile time.

---

## Deprecation

`.deprecate("…")` says a spelling is going away.  It sits on an option, an alias,
an environment variable or a sub-command, and the message is required — the words
that tell the reader what to use instead.  An empty one is refused at compile
time.

```cpp
struct [[= cli::command{"Keeps old spellings alive, loudly."}]] retro
{
  [[= cli::option{"-o,--old", "Old switch."}
      .deprecate("Use --new-flag instead.")]] int old_ = 0;
  [[= cli::option{"-n,--new", "New switch."}]] int new_ = 0;

  [[= cli::env{"RETRO_LEGACY", "Old variable."}
      .deprecate("Use RETRO_MODERN instead.")]] int old_var = 0;

  struct [[= cli::command{"Old subcommand."}.deprecate("Use `modern` instead.")]] legacy_cmd
  {
    int operator()() const { return 0; }
  } legacy{};
};
```

Deprecated means still works, not removed: nothing is refused and nothing about
parsing changes.  What changes is that the reader is told, twice — once in the
help, once on the air.

`--help` puts the advice in brackets ahead of the row's help, so a bracket says
what a row *is* and a parenthesis keeps saying what it *does*.  An item nobody
deprecated wears no mark:

```
COMMANDS:
  legacy       [deprecated: Use `modern` instead.] Old subcommand.

OPTIONS:
  -o, --old    [deprecated: Use --new-flag instead.] Old switch.
  -n, --new    New switch.
  --help       Print this message and exit.

ENVIRONMENT VARIABLES
  RETRO_LEGACY [deprecated: Use RETRO_MODERN instead.] Old variable.
```

Using the item warns on stderr and carries on as normal:

```
$ retro --old 5
warning: '--old' is deprecated: Use --new-flag instead.
```

One sentence, and the quotes hold whatever the user has for that item — the
word they typed, or the name they set:

| Deprecated | `<name>` in the warning | Warned when |
|---|---|---|
| option | the switch exactly as typed, `--old` or `-o` | it is matched |
| alias | the alias switch as typed | it is matched |
| sub-command | the verb as typed | you descend into it |
| environment variable | the variable's name | it fills the member |
| the command itself | the program's name | every run |

The command's own annotation speaks for the whole program: the root's name is
never typed, so there is nothing to catch and the warning simply says so on
each run.  Shell completion keeps offering a deprecated switch, and using one
warns the same way.

A member carrying both an option and a variable is one item spelled two ways, so
deprecating either marks both; where each spells out advice of its own, the
variable's own words answer.

An alias is another spelling of its option, so a deprecated option marks every
alias under it and each warns with the option's advice.  An alias also takes
`.deprecate()` for itself, which is how one switch retires while its option and
its siblings stay:

```cpp
[[= cli::option{"-l,--level", "Log level."},
   = cli::alias{"-q,--quiet", "Quiet.", 0}.deprecate("Use --level 0.")]] int level = 1;
```

```
  -l, --level    Log level.
  -q, --quiet    [deprecated: Use --level 0.] Quiet. (alias: --level 0)
```

```
$ retro --quiet
warning: '--quiet' is deprecated: Use --level 0.
```

Its own advice then answers for its row and its warning, and the option it
presets stays unmarked.

An argument carries no mark.  A positional is filled by position, not by a word
the caller typed, so there is no spelling to catch and no word to name in a
warning.  Say so in its help text instead:

```cpp
[[= cli::argument{"Name to greet.  Deprecated: use --name."}]] std::optional<std::string> name;
```

### Installation

```bash
# zsh
my-tool --install-completion zsh

# bash
my-tool --install-completion bash

# auto detect (uses $SHELL environment variable)
my-tool --install-completion
```

### Inline sourcing

```zsh
source <(./path/to/my-tool --show-completion zsh)
source <(./path/to/my-tool --show-completion bash)
source <(./path/to/my-tool --show-completion) # auto detect, uses $SHELL environment variable
# NOTE: this also updates your path to the binary if needed
```

### Example (from [/package/hello-cli](../package/hello-cli))

```zsh
$ cd package/hello-cli
$ cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
$ cmake --build build -j
$ source <(build/hello-cli --show-completion) # note: also updates your path to the binary
$ hello-cli -[TAB]
--help  -h  -- Print this message and exit.
--name  -n  -- Your name.
```

### Completion protocol

| Variable | Description |
|---|---|
| `_REFLEX_COMPLETE`   | Mark a completion request |
| `_REFLEX_COMP_LINE`  | Full command line typed so far |
| `_REFLEX_COMP_POINT` | Word index of the token being completed |

---

> See [tests](tests) for more examples.