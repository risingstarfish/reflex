#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

using namespace reflex;
using namespace std::string_view_literals;

/** @file
 * @brief member names that spell a C++ reserved word
 *
 * A member cannot be named `import`, so `_cli_import` is the spelling that
 * reaches the source. The prefix marks the member and is never part of the
 * name on the command line: what remains is displayed in help, matched
 * against argv, and offered by completion.
 */

namespace
{
struct[[= cli::command{"A modules-like tool, named after reserved words."}]] modules
{
  struct[[= cli::command{"Import a module."}]]
  {
    [[= cli::argument{"Module name."}]] std::string name;

    int operator()() const
    {
      std::println("import {}", name);
      return 0;
    }
  } _cli_import;

  struct[[= cli::command{"Export a module."}]]
  {
    int operator()() const
    {
      std::println("export");
      return 0;
    }
  } _cli_export;

  int operator()() const
  {
    return 0;
  }
};

struct[[= cli::command{"Print a message."}]] say
{
  [[= cli::argument{"What to print."}]] std::string _cli_template;

  [[= cli::env{"", "Where to print it."}]] cli::env_var<int> _cli_target = {0};

  int operator()() const
  {
    std::println("{}", _cli_template);
    return 0;
  }
};

// a keyword member function as a sub-command, the other shape that matches
// its name against argv
struct[[= cli::command{"Shapes."}]] shapes
{
  [[= cli::command{"Draw a line."}]] int _cli_draw([[= cli::argument{"How long."}]] int count)
  {
    for(auto _ : std::views::iota(0, count))
    {
      std::print("*");
    }
    std::println();
    return 0;
  }
};

// the mark comes off before the name is kebab-cased, so the underscores it
// carries are gone with it rather than left as leading dashes
struct[[= cli::command{"Sync tool."}]] syncer
{
  [[= cli::command{"Sync one file."}]] int
      _cli_sync_from([[= cli::argument{"Which file."}]] std::string file)
  {
    std::println("sync {}", file);
    return 0;
  }
};
} // namespace

TEST_CASE("reflex::cli: a _cli_ member is matched by the name it stands for")
{
  SUBCASE("a nested struct sub-command")
  {
    const auto [out, err] = testutils::capture_out_err(
        [] { CHECK_EQ(cli::run(modules{}, {"modules"sv, "import"sv, "core"sv}), 0); });
    CHECK(err.empty());
    CHECK_EQ(out, "import core\n");
  }

  SUBCASE("several keyword sub-commands coexist")
  {
    const auto [out, err] = testutils::capture_out_err(
        [] { CHECK_EQ(cli::run(modules{}, {"modules"sv, "export"sv}), 0); });
    CHECK(err.empty());
    CHECK_EQ(out, "export\n");
  }

  SUBCASE("a member function sub-command")
  {
    const auto [out, err] = testutils::capture_out_err(
        [] { CHECK_EQ(cli::run(shapes{}, {"shapes"sv, "draw"sv, "3"sv}), 0); });
    CHECK(err.empty());
    CHECK_EQ(out, "***\n");
  }
}

TEST_CASE("reflex::cli: the prefix names nothing on its own")
{
  // the name typed is the one displayed: `_cli_import` is never accepted
  const auto [out, err] = testutils::capture_out_err(
      [] { CHECK_NE(cli::run(modules{}, {"modules"sv, "_cli_import"sv}), 0); });
  CHECK_FALSE(err.empty());
}

TEST_CASE("reflex::cli: help shows the keyword, not the marked identifier")
{
  const auto [out, err] = testutils::capture_out_err(
      [] { CHECK_EQ(cli::run(modules{}, {"modules"sv, "--help"sv}), 0); });
  CHECK(err.empty());
  CHECK_NE(out.find("  import                   Import a module."), std::string::npos);
  CHECK_NE(out.find("  export                   Export a module."), std::string::npos);
  CHECK_EQ(out.find("_cli_"), std::string::npos);
}

TEST_CASE("reflex::cli: arguments and env vars shed the prefix too")
{
  const auto [out, err] =
      testutils::capture_out_err([] { CHECK_EQ(cli::run(say{}, {"say"sv, "--help"sv}), 0); });
  CHECK(err.empty());
  CHECK_NE(out.find("  template                 What to print."), std::string::npos);
  CHECK_NE(out.find("  TARGET                   Where to print it."), std::string::npos);
  CHECK_EQ(out.find("_cli_"), std::string::npos);
}

TEST_CASE("reflex::cli: diagnostics name the keyword, not the member")
{
  const auto [out, err] =
      testutils::capture_out_err([] { CHECK_NE(cli::run(say{}, {"say"sv}), 0); });
  CHECK_NE(err.find("missing required argument: template"), std::string::npos);
  CHECK_EQ(err.find("_cli_"), std::string::npos);
}

TEST_CASE("reflex::cli: completion offers the keyword")
{
  const auto results = testutils::complete<modules>("modules imp", 1);
  CHECK(std::ranges::contains(results, "import"sv));
  CHECK_FALSE(std::ranges::contains(results, "_cli_import"sv));
}

TEST_CASE("reflex::cli: the mark comes off before the name is cased")
{
  // Cleaving after the case conversion would leave the mark's underscores as
  // leading dashes, so `_cli_sync_from` would be typed `-cli-sync-from`.
  const auto [out, err] = testutils::capture_out_err(
      [] { CHECK_EQ(cli::run(syncer{}, {"syncer"sv, "sync-from"sv, "a.txt"sv}), 0); });
  CHECK(err.empty());
  CHECK_EQ(out, "sync a.txt\n");

  const auto [hout, herr] =
      testutils::capture_out_err([] { CHECK_EQ(cli::run(syncer{}, {"syncer"sv, "--help"sv}), 0); });
  CHECK(herr.empty());
  CHECK_NE(hout.find("sync-from"), std::string::npos);
  CHECK_EQ(hout.find("-cli-sync-from"), std::string::npos);

  const auto results = testutils::complete<syncer>("syncer sync", 1);
  CHECK(std::ranges::contains(results, "sync-from"sv));
}
