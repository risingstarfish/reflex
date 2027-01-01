#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>

using namespace reflex;
using namespace std::string_view_literals;

// Deprecation is a `.deprecate("msg")` annotation on an option, an alias, a
// sub-command, or an environment variable. Its row in --help leads with
// "[deprecated: msg]" ahead of the help; using the item — typing it, descending
// into it, filling from it — prints
//     warning: '<spelling>' is deprecated: <msg>
// on stderr and carries on as normal. Deprecated means still works, not
// removed. An argument carries no mark: a positional is filled by position, so
// there is no spelling to catch and no word the reader typed to name in a
// warning.

namespace
{
struct[[= cli::command{"Keeps old spellings alive, loudly."}]] retro
{
  [[= cli::option{"-o,--old", "Old switch."}.deprecate("Use --new flag instead.")]] int old_ = 0;

  [[= cli::option{"-n,--new", "New switch."}]] int new_ = 0;

  [[
    = cli::option{"-l,--level", "Log level."},
    = cli::alias{"-q,--quiet", "Quiet.", 0}.deprecate("Use --level 0.")
  ]] int level = 1;

  [[
    = cli::option{"-w,--warp", "Old warp count."}.deprecate("Use --speed."),
    = cli::alias{"-W", "Warp three.", 3}
  ]] int warp = 0;

  [[= cli::option{"-f,--former", "Old toggle."}.flag().deprecate("Use --latter.")]] bool former =
      false;

  [[= cli::argument{"Positional name."}]] std::optional<std::string> name;

  [[= cli::env{"RETRO_LEGACY", "Old variable."}.deprecate(
      "Use RETRO_MODERN instead.")]] int old_var = 0;

  struct[[= cli::command{"Old subcommand."}.deprecate("Use `modern` instead.")]] legacy_cmd
  {
    int operator()() const
    {
      return 0;
    }
  } legacy{};

  int operator()() const
  {
    return 0;
  }
};

auto run_retro(std::initializer_list<std::string_view> args)
{
  retro cmd{};
  int   rc              = -1;
  const auto [out, err] = testutils::capture_out_err([&] { rc = cli::run(cmd, args); });
  return std::tuple{rc, out, err, cmd};
}

bool contains(const std::string& hay, std::string_view needle)
{
  return hay.find(std::string{needle}) != std::string::npos;
}

std::string one_line(std::string_view text)
{
  std::string        flattened;
  std::istringstream words{std::string{text}};
  for(std::string word; words >> word;)
  {
    if(not flattened.empty())
    {
      flattened += ' ';
    }
    flattened += word;
  }
  return flattened;
}
} // namespace

TEST_CASE("reflex::cli: help brackets a deprecated row's advice ahead of its help")
{
  retro      cmd{};
  const auto out =
      testutils::capture_out_err([&] { cli::run(cmd, {"retro"sv, "--help"sv}); }).first;

  const auto flattened = one_line(out);

  CHECK(contains(flattened, "[deprecated: Use --new flag instead.] Old switch."));
  CHECK(contains(flattened, "[deprecated: Use --latter.] Old toggle."));
  CHECK(contains(flattened, "[deprecated: Use RETRO_MODERN instead.] Old variable."));
  CHECK(contains(flattened, "[deprecated: Use `modern` instead.] Old subcommand."));
  CHECK(contains(flattened, "[deprecated: Use --level 0.] Quiet. (alias: --level 0)"));
  CHECK(contains(flattened, "[deprecated: Use --speed.] Warp three. (alias: --warp 3)"));
  // An item nobody deprecated wears no mark, and a positional wears none even
  // beside deprecated ones: it is filled by position, so there is no spelling
  // to mark. A mark closes just before the help, so a bare "]" there means one
  // was printed.
  CHECK_FALSE(contains(flattened, "] New switch."));
  CHECK_FALSE(contains(out, "New switch. ("));
  CHECK_FALSE(contains(flattened, "] Positional name."));
  // A retired alias marks only its own row; the option it presets is live.
  CHECK_FALSE(contains(flattened, "] Log level."));
}

TEST_CASE("reflex::cli: typing a deprecated option warns on stderr and still parses")
{
  SUBCASE("the long spelling warns with the words it was typed as")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "--old"sv, "5"sv});
    CHECK(rc == 0);
    CHECK(cmd.old_ == 5);
    CHECK(contains(err, "warning: '--old' is deprecated: Use --new flag instead."));
  }
  SUBCASE("the short spelling warns too")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "-o"sv, "7"sv});
    CHECK(rc == 0);
    CHECK(cmd.old_ == 7);
    CHECK(contains(err, "warning: '-o' is deprecated:"));
  }
  SUBCASE("a deprecated flag warns and sets")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "--former"sv});
    CHECK(rc == 0);
    CHECK(cmd.former == true);
    CHECK(contains(err, "warning: '--former' is deprecated: Use --latter."));
  }
  SUBCASE("a plain option keeps the stderr to itself")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "--new"sv, "1"sv});
    CHECK(rc == 0);
    CHECK(cmd.new_ == 1);
    CHECK_FALSE(contains(err, "deprecated"));
  }
}

TEST_CASE("reflex::cli: descending into a deprecated sub-command warns")
{
  const auto [rc, out, err, cmd] = run_retro({"retro"sv, "legacy"sv});
  CHECK(rc == 0);
  CHECK(contains(err, "warning: 'legacy' is deprecated: Use `modern` instead."));
}

TEST_CASE("reflex::cli: an alias carries a mark of its own or its option's")
{
  SUBCASE("a retired alias warns with its own advice")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "--quiet"sv});
    CHECK(rc == 0);
    CHECK(cmd.level == 0);
    CHECK(contains(err, "warning: '--quiet' is deprecated: Use --level 0."));
  }
  SUBCASE("its short spelling warns the same way")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "-q"sv});
    CHECK(rc == 0);
    CHECK(cmd.level == 0);
    CHECK(contains(err, "warning: '-q' is deprecated: Use --level 0."));
  }
  SUBCASE("the live option beside a retired alias stays silent")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "--level"sv, "2"sv});
    CHECK(rc == 0);
    CHECK(cmd.level == 2);
    CHECK_FALSE(contains(err, "deprecated"));
  }
  SUBCASE("an alias of a deprecated option warns with the option's advice")
  {
    const auto [rc, out, err, cmd] = run_retro({"retro"sv, "-W"sv});
    CHECK(rc == 0);
    CHECK(cmd.warp == 3);
    CHECK(contains(err, "warning: '-W' is deprecated: Use --speed."));
  }
}

TEST_CASE("reflex::cli: a positional is filled and says nothing about deprecation")
{
  const auto [rc, out, err, cmd] = run_retro({"retro"sv, "bob"sv});
  CHECK(rc == 0);
  REQUIRE(cmd.name.has_value());
  CHECK(*cmd.name == "bob");
  CHECK_FALSE(contains(err, "name"));
}

TEST_CASE("reflex::cli: a deprecated environment variable warns when it fills")
{
  testutils::set_env("RETRO_LEGACY", "7", 1);
  const auto [rc, out, err, cmd] = run_retro({"retro"sv});
  testutils::unset_env("RETRO_LEGACY");
  CHECK(rc == 0);
  CHECK(cmd.old_var == 7);
  CHECK(contains(err, "warning: 'RETRO_LEGACY' is deprecated: Use RETRO_MODERN instead."));
}
