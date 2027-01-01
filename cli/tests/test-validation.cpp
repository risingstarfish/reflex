#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <expected>
#include <optional>

using namespace reflex;
using namespace std::string_view_literals;

// A validator is a [[= cli::validate{...}]] on an option or argument member.
// It runs after the value parsed, on the parsed value, and before the command
// stores it — so a refused value leaves the member at its default, and a
// default, which was never parsed, is never validated. A flag or a counter
// carries no parsed value, so the parser refuses a validator on one at compile
// time; that refusal cannot be exercised here.

namespace
{
std::expected<void, std::string_view> port_ok(int port)
{
  if(port < 1024 or port > 65535)
  {
    return std::unexpected("port must be between 1024 and 65535");
  }
  return {};
}

bool even_ok(int n)
{
  return n % 2 == 0;
}

// A failure with nothing to say: the report still has to read as a failure.
std::expected<void, std::string_view> always_bad(int)
{
  return std::unexpected("");
}

std::expected<void, std::string_view> small_ok(int n)
{
  if(n > 10)
  {
    return std::unexpected("size must be 10 or less");
  }
  return {};
}

struct guarded;
std::expected<void, std::string_view> not_over(const guarded& cmd, int value);

struct[[= cli::command{"Values with validators."}]] guarded
{
  std::expected<void, std::string_view> silent_ok(int value) const
  {
    if(value < 0)
    {
      return std::unexpected("silent must not be negative");
    }
    return {};
  }
  
  [[= cli::option{"-p,--port", "Port."}, = cli::validate{^^port_ok}]] //
  int port = 8080;

  [[= cli::option{"-e,--even", "An even number."}, = cli::validate{^^even_ok}]] //
  int even = 2;

  [[= cli::option{"-a,--always", "Never validates."}, = cli::validate{^^always_bad}]] //
  int always = 7;

  [[= cli::option{"-u,--under", "Must not exceed --top."}, = cli::validate{^^not_over}]] //
  int under = 0;

  [[= cli::option{"-t,--top", "The limit --under is held to."}]] //
  int top = 100;

  [[= cli::option{"-l,--list", "Even numbers, repeatable."}, = cli::validate{^^even_ok}]] //
  std::vector<int> list;

  [[= cli::option{"-s,--silent", "Checked by a member of the command."},
      = cli::validate{^^silent_ok}]] int silent = 0;

  int operator()() const
  {
    return 0;
  }
};

std::expected<void, std::string_view> not_over(const guarded& cmd, int value)
{
  if(value > cmd.top)
  {
    return std::unexpected("under must not exceed top");
  }
  return {};
}

struct[[= cli::command{"A count and trailing ports."}]] positional
{
  [[= cli::argument{"A count."}, = cli::validate{^^even_ok}]] //
  int count;

  [[= cli::argument{"Ports."}, = cli::validate{^^port_ok}]] //
  std::vector<int> ports;

  int operator()() const
  {
    return 0;
  }
};

// A validator a type carries reaches every member of that type, named once on
// the type instead of on each member.
struct port_value;
std::expected<void, std::string_view> port_value_ok(const port_value& v);

struct[[= cli::validate{^^port_value_ok}]] port_value
{
  int value;
};

constexpr parse_result<port_value> tag_invoke(
    tag_t<Parse>, std::string_view s, std::type_identity<port_value>) noexcept
{
  auto inner = parse<int>(s);
  if(not inner)
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  return {port_value{*inner}, inner.end()};
}

std::expected<void, std::string_view> port_value_ok(const port_value& v)
{
  if(v.value < 1024)
  {
    return std::unexpected("port_value must be 1024 or above");
  }
  return {};
}

struct[[= cli::command{"Typed port values."}]] typed
{
  [[= cli::argument{"Listen port."}]] //
  port_value listen;

  [[= cli::option{"--at", "Another port."}]] //
  port_value at = port_value{8080};

  int operator()() const
  {
    return 0;
  }
};

struct[[= cli::command{"Tool with a checked verb."}]] tool
{
  struct[[= cli::command{"Serve on a port."}]]
  {
    [[= cli::option{"-p,--port", "Port."}, = cli::validate{^^port_ok}]] int port = 8080;

    int operator()() const
    {
      return 0;
    }
  } serve;

  int operator()() const
  {
    return 0;
  }
};

[[= cli::command{"Report a small size."}]]
int sized([[= cli::argument{"How big."}, = cli::validate{^^small_ok}]] int size)
{
  std::println("{}", size);
  return 0;
}

/// @return the exit status and what went to stderr
auto run_guarded(std::initializer_list<std::string_view> args)
{
  guarded cmd{};
  int     rc = -1;
  const auto captured = testutils::capture_out_err([&] { rc = cli::run(cmd, args); });
  return std::pair{rc, captured.second};
}

// A validate on a command type is the whole-command check: it runs once,
// after every option, argument, and environment value is stored and before
// the command is invoked, so it sees final values in any order and reads
// flags alike.
int paired_runs = 0;

struct paired;
std::expected<void, std::string_view> paired_ok(const paired& cmd);

struct[[= cli::command{"A whole-command check."}, = cli::validate{^^paired_ok}]] paired
{
  [[= cli::option{"-u,--under", "Must not exceed --top."}]] //
  int under = 0;

  [[= cli::option{"-t,--top", "The limit --under is held to."}]] //
  int top = 100;

  [[= cli::option{"-p,--port", "Port."}, = cli::validate{^^port_ok}]] //
  int port = 8080;

  [[= cli::option{"-s,--skip", "Skip unless --ceiling answers."}.flag()]] //
  bool skip = false;

  [[= cli::env{"PAIRED_CEILING"}]] int ceiling = 0;

  int operator()() const
  {
    ++paired_runs;
    return 0;
  }
};

std::expected<void, std::string_view> paired_ok(const paired& cmd)
{
  if(cmd.under > cmd.top)
  {
    return std::unexpected("under must not exceed top");
  }
  if(cmd.skip and cmd.ceiling == 0)
  {
    return std::unexpected("skip needs a ceiling");
  }
  return {};
}

// counts the invocations the check allowed, from zero
auto run_paired(std::initializer_list<std::string_view> args)
{
  paired_runs  = 0;
  paired     cmd{};
  int        rc = -1;
  const auto captured = testutils::capture_out_err([&] { rc = cli::run(cmd, args); });
  return std::tuple{rc, captured.second, paired_runs};
}

// A base carries the check its command runs.
struct top_base;
std::expected<void, std::string_view> top_base_ok(const top_base& cmd);

struct[[= cli::validate{^^top_base_ok}]] top_base
{
  [[= cli::option{"-t,--top", "The limit."}]] int top = 100;
};

std::expected<void, std::string_view> top_base_ok(const top_base& cmd)
{
  if(cmd.top <= 0)
  {
    return std::unexpected("top must be positive");
  }
  return {};
}

struct[[= cli::command{"Inherits its check from a base."}]] inherited : top_base
{
  int operator()() const
  {
    return 0;
  }
};

// The same answer shapes as a member validator: bool, and an empty message.
struct summed;
bool sums_small(const summed& cmd);

struct[[= cli::command{"Sums under a bool check."}, = cli::validate{^^sums_small}]] summed
{
  [[= cli::option{"-a,--a", "First addend."}]] int a = 0;
  [[= cli::option{"-b,--b", "Second addend."}]] int b = 0;

  int operator()() const
  {
    return 0;
  }
};

bool sums_small(const summed& cmd)
{
  return cmd.a + cmd.b <= 10;
}

struct hushed;
std::expected<void, std::string_view> hush_ok(const hushed& cmd);

struct[[= cli::command{"Fails without a word."}, = cli::validate{^^hush_ok}]] hushed
{
  [[= cli::option{"-x,--x", "Any value."}]] int x = 0;

  int operator()() const
  {
    return 0;
  }
};

std::expected<void, std::string_view> hush_ok(const hushed& cmd)
{
  if(cmd.x != 0)
  {
    return std::unexpected("");
  }
  return {};
}

// The optional answer shape: an engaged optional is the error, holding the
// message; nullopt is the pass.
std::optional<std::string> named_ok(std::string_view name)
{
  if(name == "bad")
  {
    return "name must not be bad";
  }
  return std::nullopt;
}

// A custom type shaped like an expected: has_value() decides, error() speaks.
struct check_result
{
  bool        engaged;
  std::string text;

  bool has_value() const
  {
    return engaged;
  }
  std::string error() const
  {
    return text;
  }
};

// The same answer by view — safe, the report copies while the result lives.
std::optional<std::string_view> word_ok(std::string_view word)
{
  if(word == "bad")
  {
    return "word must not be bad";
  }
  return std::nullopt;
}

check_result mode_ok(std::string_view mode)
{
  if(mode == "bad")
  {
    return check_result{false, "mode must not be bad"};
  }
  if(mode == "mute")
  {
    return check_result{false, ""};
  }
  return check_result{true, ""};
}

// A custom type shaped like a bool status that carries its text — by view
// over a literal, which the eager copy into the report keeps alive.
struct verdict
{
  bool             good;
  std::string_view text;

  explicit operator bool() const
  {
    return good;
  }
  std::string_view error() const
  {
    return text;
  }
};

verdict tag_ok(std::string_view tag)
{
  if(tag == "bad")
  {
    return verdict{false, "tag must not be bad"};
  }
  return verdict{true, ""};
}

struct[[= cli::command{"Checks answering with optional or a custom type."}]] shaped
{
  [[= cli::option{"-n,--name", "Checked by an optional."}, = cli::validate{^^named_ok}]] //
  std::string name = "set";

  [[= cli::option{"-m,--mode", "Checked like an expected."}, = cli::validate{^^mode_ok}]] //
  std::string mode = "run";

  [[= cli::option{"-t,--tag", "Checked like a bool that carries text."},
      = cli::validate{^^tag_ok}]] //
  std::string tag = "v1";

  [[= cli::option{"-w,--word", "Checked by an optional holding a view."}, = cli::validate{^^word_ok}]] //
  std::string word = "hi";

  int operator()() const
  {
    return 0;
  }
};
} // namespace

TEST_CASE("reflex::cli: an option validator gates the value it is given")
{
  SUBCASE("a value that validates is stored")
  {
    guarded cmd{};
    int     rc = -1;
    const auto captured
        = testutils::capture_out_err([&] { rc = cli::run(cmd, {"guarded"sv, "--port"sv, "9000"sv}); });
    CHECK(rc == 0);
    CHECK(captured.second.empty());
    CHECK(cmd.port == 9000);
  }
  SUBCASE("a value the validator refuses is reported with its message")
  {
    guarded cmd{};
    int     rc = -1;
    const auto captured
        = testutils::capture_out_err([&] { rc = cli::run(cmd, {"guarded"sv, "--port"sv, "80"sv}); });
    CHECK(rc != 0);
    CHECK(
        captured.second.find(
            "invalid value for option --port: 80 (port must be between 1024 and 65535)")
        != std::string::npos);
    CHECK(cmd.port == 8080); // the refused value was never stored
  }
  SUBCASE("a parse failure keeps reporting its errc, not a validation message")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--port"sv, "abc"sv});
    CHECK(rc != 0);
    // The parse failure keeps the errc's own wording — the errno category,
    // not a validator's message.
    CHECK(err.find("invalid value for option --port: abc") != std::string::npos);
    CHECK(err.find("Invalid argument") != std::string::npos);
    CHECK(err.find("failed validation") == std::string::npos);
  }
  SUBCASE("an absent option validates nothing — defaults are not values passed in")
  {
    // --always fails against any value, yet an unset --always with its default
    // of 7 has to pass: the validator runs on parsed values only.
    const auto [rc, err] = run_guarded({"guarded"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
  }
}

TEST_CASE("reflex::cli: a validator that answers with bool or with no message still reads clearly")
{
  SUBCASE("a bool validator passes on true")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--even"sv, "4"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
  }
  SUBCASE("a bool validator reports the fallback on false")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--even"sv, "3"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option --even: 3 (failed validation)") != std::string::npos);
  }
  SUBCASE("an empty message is replaced so a failure never reads as (Success)")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--always"sv, "1"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option --always: 1 (failed validation)") != std::string::npos);
    CHECK(err.find("Success") == std::string::npos);
  }
}

TEST_CASE("reflex::cli: a validator may take the command before the value")
{
  SUBCASE("the command is readable")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--top"sv, "50"sv, "--under"sv, "40"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
  }
  SUBCASE("and the refusal names the constraint")
  {
    const auto [rc, err]
        = run_guarded({"guarded"sv, "--top"sv, "50"sv, "--under"sv, "60"sv});
    CHECK(rc != 0);
    CHECK(err.find("invalid value for option --under: 60 (under must not exceed top)")
          != std::string::npos);
  }
}

TEST_CASE("reflex::cli: a member function can be the validator")
{
  SUBCASE("a member validator passes")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--silent"sv, "1"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
  }
  SUBCASE("a member validator refuses")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "--silent"sv, "-1"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option --silent: -1 (silent must not be negative)")
        != std::string::npos);
  }
}

TEST_CASE("reflex::cli: a repeated option validates each element as it arrives")
{
  SUBCASE("every element good")
  {
    guarded cmd{};
    int     rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(cmd, {"guarded"sv, "-l"sv, "2"sv, "-l"sv, "4"sv}); });
    CHECK(rc == 0);
    CHECK(cmd.list == std::vector{2, 4});
  }
  SUBCASE("the second element is the one reported")
  {
    const auto [rc, err] = run_guarded({"guarded"sv, "-l"sv, "2"sv, "-l"sv, "3"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option -l: 3 (failed validation)") != std::string::npos);
  }
}

TEST_CASE("reflex::cli: an argument validator answers the same way")
{
  SUBCASE("both argument slots good")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(positional{}, {"positional"sv, "4"sv, "8080"sv}); });
    CHECK(rc == 0);
    CHECK(captured.second.empty());
  }
  SUBCASE("a refused positional names the argument, not an option")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(positional{}, {"positional"sv, "3"sv, "8080"sv}); });
    CHECK(rc != 0);
    CHECK(
        captured.second.find("invalid argument value: 3 (failed validation)")
        != std::string::npos);
  }
  SUBCASE("a repeated positional validates each element")
  {
    int        rc = -1;
    // The first element passes, so it is the second that gets named — each
    // element is checked as it is parsed, not in one sweep at the end.
    const auto captured = testutils::capture_out_err([&] {
      rc = cli::run(positional{}, {"positional"sv, "4"sv, "8080"sv, "70000"sv});
    });
    CHECK(rc != 0);
    CHECK(
        captured.second.find(
            "invalid argument value: 70000 (port must be between 1024 and 65535)")
        != std::string::npos);
  }
}

TEST_CASE("reflex::cli: a validator a type carries reaches every member of that type")
{
  SUBCASE("on an argument, with no annotation on the member")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(typed{}, {"typed"sv, "9000"sv}); });
    CHECK(rc == 0);
    CHECK(captured.second.empty());
  }
  SUBCASE("an argument of the validated type is refused")
  {
    int        rc = -1;
    const auto captured
        = testutils::capture_out_err([&] { rc = cli::run(typed{}, {"typed"sv, "80"sv}); });
    CHECK(rc != 0);
    CHECK(
        captured.second.find("invalid argument value: 80 (port_value must be 1024 or above)")
        != std::string::npos);
  }
  SUBCASE("an option of the validated type is refused the same")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(typed{}, {"typed"sv, "9000"sv, "--at"sv, "80"sv}); });
    CHECK(rc != 0);
    CHECK(
        captured.second.find(
            "invalid value for option --at: 80 (port_value must be 1024 or above)")
        != std::string::npos);
  }
  SUBCASE("the type's default is not validated")
  {
    int        rc = -1;
    const auto captured
        = testutils::capture_out_err([&] { rc = cli::run(typed{}, {"typed"sv, "9000"sv}); });
    CHECK(rc == 0); // --at keeps its 8080 default, untouched by the validator
  }
}

TEST_CASE("reflex::cli: validators apply below a sub-command")
{
  SUBCASE("the sub-command's option validates")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(tool{}, {"tool"sv, "serve"sv, "--port"sv, "9000"sv}); });
    CHECK(rc == 0);
    CHECK(captured.second.empty());
  }
  SUBCASE("and refuses with the option spelled as typed")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(tool{}, {"tool"sv, "serve"sv, "--port"sv, "80"sv}); });
    CHECK(rc != 0);
    CHECK(
        captured.second.find(
            "invalid value for option --port: 80 (port must be between 1024 and 65535)")
        != std::string::npos);
  }
}

TEST_CASE("reflex::cli: a function command validates its parameters")
{
  SUBCASE("a parameter that validates")
  {
    const auto captured
        = testutils::capture_out_err([] { CHECK_EQ(cli::run<^^sized>({"sized"sv, "7"sv}), 0); });
    CHECK(captured.second.empty());
  }
  SUBCASE("a parameter the validator refuses")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run<^^sized>({"sized"sv, "11"sv}); });
    CHECK(rc != 0);
    CHECK(
        captured.second.find("invalid argument value: 11 (size must be 10 or less)")
        != std::string::npos);
  }
}

TEST_CASE("reflex::cli: a validate on the command checks the finished command")
{
  SUBCASE("a passing check lets the command run")
  {
    const auto [rc, err, runs] = run_paired({"paired"sv, "-t"sv, "50"sv, "-u"sv, "40"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
    CHECK(runs == 1);
  }
  SUBCASE("the check sees final values in either order")
  {
    // A per-value validator would need the second-written option to catch
    // this; the command check reads both after all tokens have landed.
    const auto [rc1, err1, runs1] = run_paired({"paired"sv, "-t"sv, "50"sv, "-u"sv, "60"sv});
    CHECK(rc1 != 0);
    CHECK(err1.find("invalid options: under must not exceed top") != std::string::npos);
    CHECK(runs1 == 0); // the refused command never ran

    const auto [rc2, err2, runs2] = run_paired({"paired"sv, "-u"sv, "60"sv, "-t"sv, "50"sv});
    CHECK(rc2 != 0);
    CHECK(err2.find("invalid options: under must not exceed top") != std::string::npos);
    CHECK(runs2 == 0);
  }
  SUBCASE("the refusal names the command, not one option's token")
  {
    const auto [rc, err, runs] = run_paired({"paired"sv, "-u"sv, "60"sv, "-t"sv, "50"sv});
    CHECK(rc != 0);
    CHECK(err.find("invalid options:") != std::string::npos);
    CHECK(err.find("invalid value for option") == std::string::npos);
  }
  SUBCASE("the check reads flags")
  {
    testutils::unset_env("PAIRED_CEILING");
    const auto [rc, err, runs] = run_paired({"paired"sv, "--skip"sv});
    CHECK(rc != 0);
    CHECK(err.find("invalid options: skip needs a ceiling") != std::string::npos);
    CHECK(runs == 0);
  }
  SUBCASE("the check sees environment values, applied before it runs")
  {
    testutils::set_env("PAIRED_CEILING", "10", 1);
    const auto [rc, err, runs] = run_paired({"paired"sv, "--skip"sv});
    testutils::unset_env("PAIRED_CEILING");
    CHECK(rc == 0);
    CHECK(err.empty());
    CHECK(runs == 1);
  }
  SUBCASE("defaults are values the check can read")
  {
    // Unlike a member validator, which never sees a default, the check runs
    // on the command even when no option was typed — here it passes on them.
    const auto [rc, err, runs] = run_paired({"paired"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
    CHECK(runs == 1);
  }
  SUBCASE("a member validator still refuses its token first")
  {
    // Both tiers would refuse this line; the per-value report names --port.
    const auto [rc, err, runs] =
        run_paired({"paired"sv, "-t"sv, "50"sv, "-u"sv, "60"sv, "--port"sv, "80"sv});
    CHECK(rc != 0);
    CHECK(err.find("invalid value for option --port: 80") != std::string::npos);
    CHECK(err.find("invalid options:") == std::string::npos);
    CHECK(runs == 0);
  }
}

TEST_CASE("reflex::cli: a base can carry the check its command runs")
{
  SUBCASE("the inherited check refuses")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(inherited{}, {"inherited"sv, "--top"sv, "0"sv}); });
    CHECK(rc != 0);
    CHECK(captured.second.find("invalid options: top must be positive") != std::string::npos);
  }
  SUBCASE("and passes its own option through")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(inherited{}, {"inherited"sv, "--top"sv, "5"sv}); });
    CHECK(rc == 0);
    CHECK(captured.second.empty());
  }
}

TEST_CASE("reflex::cli: a command check answers like a validator does")
{
  SUBCASE("a bool check passes on true")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(summed{}, {"summed"sv, "-a"sv, "2"sv, "-b"sv, "3"sv}); });
    CHECK(rc == 0);
    CHECK(captured.second.empty());
  }
  SUBCASE("a bool check reports the fallback on false")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(summed{}, {"summed"sv, "-a"sv, "9"sv, "-b"sv, "9"sv}); });
    CHECK(rc != 0);
    CHECK(captured.second.find("invalid options: failed validation") != std::string::npos);
  }
  SUBCASE("an empty message is replaced so a failure never reads bare")
  {
    int        rc = -1;
    const auto captured = testutils::capture_out_err(
        [&] { rc = cli::run(hushed{}, {"hushed"sv, "-x"sv, "1"sv}); });
    CHECK(rc != 0);
    CHECK(captured.second.find("invalid options: failed validation") != std::string::npos);
    CHECK(captured.second.find("Success") == std::string::npos);
  }
}

TEST_CASE("reflex::cli: a validator may answer with optional or a custom result type")
{
  auto run_shaped = [](std::initializer_list<std::string_view> args) {
    shaped     cmd{};
    int        rc = -1;
    const auto captured = testutils::capture_out_err([&] { rc = cli::run(cmd, args); });
    return std::pair{rc, captured.second};
  };

  SUBCASE("nullopt, an engaged custom type, and a true status all pass")
  {
    const auto [rc, err]
        = run_shaped({"shaped"sv, "--name"sv, "fine"sv, "--mode"sv, "go"sv, "--tag"sv, "new"sv});
    CHECK(rc == 0);
    CHECK(err.empty());
  }
  SUBCASE("an engaged optional is the error and carries the message")
  {
    const auto [rc, err] = run_shaped({"shaped"sv, "--name"sv, "bad"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option --name: bad (name must not be bad)") != std::string::npos);
  }
  SUBCASE("a custom expected reports its message")
  {
    const auto [rc, err] = run_shaped({"shaped"sv, "--mode"sv, "bad"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option --mode: bad (mode must not be bad)") != std::string::npos);
  }
  SUBCASE("a custom expected with nothing to say reads as a plain failure")
  {
    const auto [rc, err] = run_shaped({"shaped"sv, "--mode"sv, "mute"sv});
    CHECK(rc != 0);
    CHECK(err.find("invalid value for option --mode: mute (failed validation)") != std::string::npos);
  }
  SUBCASE("a custom bool status carries its text, view over a literal included")
  {
    const auto [rc, err] = run_shaped({"shaped"sv, "--tag"sv, "bad"sv});
    CHECK(rc != 0);
    CHECK(err.find("invalid value for option --tag: bad (tag must not be bad)") != std::string::npos);
  }
  SUBCASE("an optional holding a view carries the message too")
  {
    const auto [rc, err] = run_shaped({"shaped"sv, "--word"sv, "bad"sv});
    CHECK(rc != 0);
    CHECK(
        err.find("invalid value for option --word: bad (word must not be bad)") != std::string::npos);
  }
}
