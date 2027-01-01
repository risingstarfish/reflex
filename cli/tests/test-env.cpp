#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using namespace reflex;
using namespace testutils;
using namespace std::string_view_literals;

namespace
{
struct observed
{
  std::string level{};
  int         workers = 0;
  bool        verbose = false;
};

observed seen{};

// One member answers to two doors. The command line speaks first, the
// environment second, the initializer last — so the command body reads one
// value and never merges sources itself.
struct[[= cli::command{"A tool fed by flags and variables."}]] forge
{
  // The env door carries only its name: the option owns the sentence.
  [[= cli::option{"-l,--level", "How loudly to log."}, = cli::env{"FORGE_LEVEL"}]] //
      std::string log_level = "info";

  [[= cli::env{"FORGE_WORKERS", "Worker count."}]] //
      int workers = 1;

  [[= cli::option{"-v,--verbose", "Log more."}.flag(), = cli::env{"FORGE_VERBOSE"}]] //
      bool verbose = false;

  int operator()() const
  {
    seen = observed{log_level, workers, verbose};
    return 0;
  }
};

auto run_forge(std::initializer_list<std::string_view> args)
{
  int  rc       = -1;
  auto captured = capture_out_err([&] { rc = cli::run(forge{}, args); });
  return std::pair{rc, captured.second};
}

// The variable for the duration of one case: what a test sets, it also clears.
class scoped_env
{
public:
  scoped_env(const char* name, std::optional<const char*> value) : _name{name}
  {
    if(value)
    {
      testutils::set_env(_name.c_str(), *value, 1);
    }
    else
    {
      testutils::unset_env(_name.c_str());
    }
  }

  ~scoped_env()
  {
    testutils::unset_env(_name.c_str());
  }

private:
  std::string _name;
};
} // namespace

TEST_CASE("reflex::cli: an environment variable initialises the member that names it")
{
  const scoped_env level{"FORGE_LEVEL", "debug"};
  const scoped_env workers{"FORGE_WORKERS", "4"};
  const scoped_env verbose{"FORGE_VERBOSE", "true"};

  const auto [rc, err] = run_forge({"forge"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(seen.level, "debug");
  CHECK_EQ(seen.workers, 4);
  CHECK(seen.verbose);
}

TEST_CASE("reflex::cli: the command line overrules the environment")
{
  const scoped_env level{"FORGE_LEVEL", "debug"};
  const scoped_env workers{"FORGE_WORKERS", std::nullopt};

  const auto [rc, err] = run_forge({"forge"sv, "--level"sv, "trace"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(seen.level, "trace");
}

TEST_CASE("reflex::cli: a flag overrules the environment by presence")
{
  const scoped_env verbose{"FORGE_VERBOSE", "false"};

  const auto [rc, err] = run_forge({"forge"sv, "--verbose"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK(seen.verbose);
}

TEST_CASE("reflex::cli: a member neither flag nor variable reached keeps its default")
{
  const scoped_env level{"FORGE_LEVEL", std::nullopt};
  const scoped_env workers{"FORGE_WORKERS", std::nullopt};
  const scoped_env verbose{"FORGE_VERBOSE", std::nullopt};

  const auto [rc, err] = run_forge({"forge"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(seen.level, "info");
  CHECK_EQ(seen.workers, 1);
  CHECK_FALSE(seen.verbose);
}

TEST_CASE("reflex::cli: an environment variable that does not parse is refused")
{
  const scoped_env workers{"FORGE_WORKERS", "lots"};

  const auto [rc, err] = run_forge({"forge"sv});
  CHECK_NE(rc, 0);
  CHECK_NE(err.find("invalid value for environment variable FORGE_WORKERS"), std::string::npos);
  CHECK_NE(err.find("lots"), std::string::npos);
}

TEST_CASE("reflex::cli: a member with both doors is printed at both places")
{
  int  rc  = -1;
  auto out = capture_out_err([&] { rc = cli::run(forge{}, {"forge"sv, "--help"sv}); }).first;
  CHECK_EQ(rc, 0);

  // The option names the variable it shares, and the variable's own row at
  // the bottom speaks the option's sentence — stated once, printed twice.
  CHECK_NE(out.find("How loudly to log. [env: FORGE_LEVEL]"), std::string::npos);
  const auto env_row = out.find("  FORGE_LEVEL");
  CHECK_NE(env_row, std::string::npos);
  CHECK_NE(out.find("How loudly to log.", env_row), std::string::npos);
  // A member with one door prints from that door alone.
  CHECK_NE(out.find("Worker count."), std::string::npos);
}

TEST_CASE("reflex::cli: a variable exported empty counts as unset")
{
  const scoped_env workers{"FORGE_WORKERS", ""};

  const auto [rc, err] = run_forge({"forge"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(seen.workers, 1);
}
