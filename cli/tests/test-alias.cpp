#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace reflex;
using namespace std::string_view_literals;

// An alias is a compile-time annotation on an option's member that names extra
// switches. Typing one stores a fixed authored value in the member — like a
// flag, it consumes no value token — while the option's own switch still parses
// normally. Each alias prints as its own row beneath its option, help auto-
// suffixed "(alias: <option switch> <value-text>)".

namespace
{
enum class[[= derive(Parse)]] level
{
  trace,
  debug,
  info,
  err,
};

// An enum option carrying two aliases and an environment door, and a float
// option carrying one alias.
struct[[= cli::command{"Log levels with alias switches."}]] logdemo
{
  [[
      = cli::option{"--log-level", "Log level."}.default_text(level::info),
      = cli::alias{"-v,--verbose", "Verbose logging.", level::debug},
      = cli::alias{"-q,--quiet", "Only errors.", level::err},
      = cli::env{"LOGDEMO_LEVEL"}
  ]] level log_level = level::info;

  [[= cli::option{"-s,--scale", "Scale."}.default_text(2.0),
      = cli::alias{"-f,--fast", "Fast preset.", 4.0}]] double scale = 2.0;

  int operator()() const
  {
    return 0;
  }
};

// An option spelled with only a short switch: the alias row names that short
// switch as its parent.
struct[[= cli::command{"A short-only option and its alias."}]] shortparent
{
  [[= cli::option{"-o", "Offset."}.default_text(5), = cli::alias{"--deep", "Go deep.", 9}]] int
      offset = 5;

  int operator()() const
  {
    return 0;
  }
};

// Alias values across every accepted type: bool, integer, and floating point.
struct[[= cli::command{"Alias values across types."}]] types
{
  [[= cli::option{"-f,--flag", "A flag value."}.default_text(false),
      = cli::alias{"--on", "Turn on.", true},
      = cli::alias{"--off", "Turn off.", false}]] bool flag = false;

  [[= cli::option{"-l,--level", "A level."}.default_text(1), = cli::alias{"--hi", "High.", 10}]] int
      level_ = 1;

  [[= cli::option{"-r,--rate", "A rate."}.default_text(1.0), = cli::alias{"--max", "Max.", 2.5}]]
      double rate = 1.0;

  int operator()() const
  {
    return 0;
  }
};

// Two options, each with its own alias, to check each alias row rides directly
// beneath the option it belongs to.
struct[[= cli::command{"Two options each with an alias."}]] interleaved
{
  [[= cli::option{"-a,--alpha", "First."}.default_text(1), = cli::alias{"--aa", "Alpha max.", 11}]]
      int alpha = 1;

  [[= cli::option{"-b,--beta", "Second."}.default_text(2), = cli::alias{"--bb", "Beta max.", 22}]]
      int beta = 2;

  int operator()() const
  {
    return 0;
  }
};

std::vector<std::string> lines_of(const std::string& s)
{
  std::vector<std::string> v;
  std::istringstream       ss{s};
  for(std::string line; std::getline(ss, line);)
  {
    v.push_back(line);
  }
  return v;
}

bool contains(const std::string& hay, std::string_view needle)
{
  return hay.find(std::string{needle}) != std::string::npos;
}

// The index of the first line whose text (after its indent) starts with needle.
std::ptrdiff_t line_starting_with(const std::vector<std::string>& lines, std::string_view needle)
{
  for(std::size_t i = 0; i < lines.size(); ++i)
  {
    auto content = lines[i].find_first_not_of(' ');
    if(content != std::string::npos and std::string_view{lines[i]}.substr(content).starts_with(needle))
    {
      return static_cast<std::ptrdiff_t>(i);
    }
  }
  return -1;
}

template <typename Cmd> std::string help_of(Cmd& cmd, std::string_view name)
{
  return testutils::capture_out_err([&] { cli::run(cmd, {name, "--help"sv}); }).first;
}
} // namespace

TEST_CASE("reflex::cli: an alias switch stores its authored value and consumes no token")
{
  SUBCASE("no switch keeps the member default")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv}) == 0);
    CHECK(cmd.log_level == level::info);
    CHECK(cmd.scale == 2.0);
  }
  SUBCASE("the short and long alias spellings both set the value")
  {
    logdemo short_way{};
    CHECK(cli::run(short_way, {"logdemo"sv, "-v"sv}) == 0);
    CHECK(short_way.log_level == level::debug);

    logdemo long_way{};
    CHECK(cli::run(long_way, {"logdemo"sv, "--verbose"sv}) == 0);
    CHECK(long_way.log_level == level::debug);
  }
  SUBCASE("the second alias reaches its own value")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "-q"sv}) == 0);
    CHECK(cmd.log_level == level::err);
  }
  SUBCASE("the option's own switch still parses a value")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "--log-level"sv, "trace"sv}) == 0);
    CHECK(cmd.log_level == level::trace);
  }
  SUBCASE("a float alias stores its authored value")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "-f"sv}) == 0);
    CHECK(cmd.scale == 4.0);
  }
  SUBCASE("an alias takes no value token: the next token is still parsed")
  {
    // If -v swallowed the following -f as its value, -f would never apply.
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "-v"sv, "-f"sv}) == 0);
    CHECK(cmd.log_level == level::debug);
    CHECK(cmd.scale == 4.0);
  }
}

TEST_CASE("reflex::cli: the last of an alias and the option to appear wins")
{
  SUBCASE("an alias after the option overrides it")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "--log-level"sv, "trace"sv, "-v"sv}) == 0);
    CHECK(cmd.log_level == level::debug);
  }
  SUBCASE("the option after an alias overrides it")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "-v"sv, "--log-level"sv, "trace"sv}) == 0);
    CHECK(cmd.log_level == level::trace);
  }
  SUBCASE("two aliases in turn — the last typed wins")
  {
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "-v"sv, "-q"sv}) == 0);
    CHECK(cmd.log_level == level::err);
  }
}

TEST_CASE("reflex::cli: a typed alias suppresses the environment value")
{
  SUBCASE("the environment fills the member when nothing is typed")
  {
    testutils::set_env("LOGDEMO_LEVEL", "trace", 1);
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv}) == 0);
    testutils::unset_env("LOGDEMO_LEVEL");
    CHECK(cmd.log_level == level::trace);
  }
  SUBCASE("an alias beats the environment")
  {
    testutils::set_env("LOGDEMO_LEVEL", "trace", 1);
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "-q"sv}) == 0);
    testutils::unset_env("LOGDEMO_LEVEL");
    CHECK(cmd.log_level == level::err);
  }
  SUBCASE("the option beats the environment")
  {
    testutils::set_env("LOGDEMO_LEVEL", "trace", 1);
    logdemo cmd{};
    CHECK(cli::run(cmd, {"logdemo"sv, "--log-level"sv, "debug"sv}) == 0);
    testutils::unset_env("LOGDEMO_LEVEL");
    CHECK(cmd.log_level == level::debug);
  }
}

TEST_CASE("reflex::cli: each alias prints as its own row beneath its option")
{
  logdemo cmd{};
  const auto  out   = help_of(cmd, "logdemo"sv);
  const auto  lines = lines_of(out);

  SUBCASE("the enum aliases render with the long option switch as parent")
  {
    CHECK(contains(out, "Verbose logging. (alias: --log-level debug)"));
    CHECK(contains(out, "Only errors. (alias: --log-level err)"));
  }
  SUBCASE("the float alias renders with the .0 float and the long option switch")
  {
    CHECK(contains(out, "Fast preset. (alias: --scale 4.0)"));
  }
  SUBCASE("the option rows still carry their defaults and env door")
  {
    CHECK(contains(out, "Log level. (default: info) [env: LOGDEMO_LEVEL]"));
    CHECK(contains(out, "Scale. (default: 2.0)"));
  }
  SUBCASE("an alias row sits directly beneath the option it belongs to")
  {
    const auto option_line = line_starting_with(lines, "--log-level");
    const auto verbose     = line_starting_with(lines, "-v, --verbose");
    const auto quiet       = line_starting_with(lines, "-q, --quiet");
    REQUIRE(option_line >= 0);
    CHECK(verbose == option_line + 1);
    CHECK(quiet == option_line + 2);
  }
  SUBCASE("interleaved options keep their aliases grouped with their own option")
  {
    interleaved c{};
    const auto  iout   = help_of(c, "interleaved"sv);
    const auto  ilines = lines_of(iout);
    CHECK(contains(iout, "Alpha max. (alias: --alpha 11)"));
    CHECK(contains(iout, "Beta max. (alias: --beta 22)"));
    const auto a_row = line_starting_with(ilines, "-a, --alpha");
    const auto aa    = line_starting_with(ilines, "--aa");
    const auto b_row = line_starting_with(ilines, "-b, --beta");
    REQUIRE(a_row >= 0);
    REQUIRE(b_row >= 0);
    CHECK(aa == a_row + 1); // the --aa alias rides --alpha, before --beta
    CHECK(aa < b_row);
  }
}

TEST_CASE("reflex::cli: a short-only option names its short switch as the alias parent")
{
  shortparent cmd{};
  const auto  out = help_of(cmd, "shortparent"sv);
  CHECK(contains(out, "Offset. (default: 5)"));
  CHECK(contains(out, "Go deep. (alias: -o 9)"));
}

TEST_CASE("reflex::cli: alias values render across bool, integer, and floating point")
{
  types cmd{};
  const auto out = help_of(cmd, "types"sv);
  CHECK(contains(out, "Turn on. (alias: --flag true)"));
  CHECK(contains(out, "Turn off. (alias: --flag false)"));
  CHECK(contains(out, "High. (alias: --level 10)"));
  CHECK(contains(out, "Max. (alias: --rate 2.5)"));
}

TEST_CASE("reflex::cli: an alias sets members of every accepted value type at parse")
{
  SUBCASE("bool alias")
  {
    types on{};
    CHECK(cli::run(on, {"types"sv, "--on"sv}) == 0);
    CHECK(on.flag == true);
    types off{};
    CHECK(cli::run(off, {"types"sv, "--off"sv}) == 0);
    CHECK(off.flag == false);
  }
  SUBCASE("integer alias")
  {
    types cmd{};
    CHECK(cli::run(cmd, {"types"sv, "--hi"sv}) == 0);
    CHECK(cmd.level_ == 10);
  }
  SUBCASE("floating-point alias")
  {
    types cmd{};
    CHECK(cli::run(cmd, {"types"sv, "--max"sv}) == 0);
    CHECK(cmd.rate == 2.5);
  }
}
