#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

using namespace reflex;
using namespace testutils;
using namespace std::string_view_literals;

/** @file
 * @brief document_env: a command listing variables it does not own
 *
 * A parent that shares its variables with every sub-command through a base
 * owns none of them, and so lists none in its own help. A document_env on a
 * static member names the shared struct, and its variables are listed there
 * too. Only the help sees that list: the environment is still read into the
 * members a command owns, never into a merely documented one.
 */

namespace
{
/// The variables every verb inherits.
struct shared_env
{
  [[= cli::env{"SHARED_WORKERS", "Worker count."}]] //
      int workers = 1;

  // Both doors: the environment row speaks the option's sentence.
  [[= cli::option{"-t,--token", "Bearer token."}, = cli::env{"SHARED_TOKEN"}]] //
      std::string token = "anon";

  // A member without an env door is not what document_env documents.
  [[= cli::option{"--plain", "Never an environment variable."}]] bool plain = false;
};

/// The motivating shape: verbs own their variables through the base, and the
/// parent only names them so its own help lists them as well.
struct[[= cli::command{"Deploys the thing."}]] deploy
{
  [[= cli::document_env{^^shared_env}]] static constexpr cli::document_env shared_docs{};

  struct[[= cli::command{"Push it out."}]] : shared_env
  {
    int operator()() const
    {
      std::println("{} {}", workers, token);
      return 0;
    }
  } push;
};

/// Documents variables it does not own at all: it prints them but never reads
/// them. It owns one variable of its own, which is listed before the
/// documented ones.
struct[[= cli::command{"Stands alone."}]] lone
{
  [[= cli::env{"LONE_HOME", "Where lone keeps things."}]] std::string home = ".";

  [[= cli::document_env{^^shared_env}]] static constexpr cli::document_env shared_docs{};

  int operator()() const
  {
    std::println("{}", home);
    return 0;
  }
};

/// Owns what it documents: each variable still appears exactly once.
struct[[= cli::command{"Owns what it documents."}]] both : shared_env
{
  [[= cli::document_env{^^shared_env}]] static constexpr cli::document_env shared_docs{};

  int operator()() const
  {
    return 0;
  }
};

/// An annotation that names nothing, which lists nothing.
struct[[= cli::command{"Documents nothing."}]] nothing
{
  [[= cli::document_env{}]] static constexpr cli::document_env no_docs{};

  int operator()() const
  {
    return 0;
  }
};

// The variable for the duration of one case: what a test sets, it also clears.
class scoped_env
{
public:
  scoped_env(const char* name, std::optional<const char*> value) : _name{name}
  {
    if(value)
    {
      ::setenv(_name.c_str(), *value, 1);
    }
    else
    {
      ::unsetenv(_name.c_str());
    }
  }

  ~scoped_env()
  {
    ::unsetenv(_name.c_str());
  }

private:
  std::string _name;
};

int count_of(std::string_view text, std::string_view needle)
{
  int seen = 0;
  for(auto at = text.find(needle); at != std::string_view::npos; at = text.find(needle, at + 1))
  {
    ++seen;
  }
  return seen;
}
} // namespace

TEST_CASE("reflex::cli: document_env lists the shared variables in the parent's help")
{
  const auto [out, err] =
      capture_out_err([] { cli::run(deploy{}, {"deploy"sv, "--help"sv}); });

  CHECK(out.find("ENVIRONMENT VARIABLES") != std::string::npos);
  CHECK(out.find("SHARED_WORKERS") != std::string::npos);
  CHECK(out.find("Worker count.") != std::string::npos);
  // A member with both doors is listed from the option's sentence…
  CHECK(out.find("Bearer token.") != std::string::npos);
  // …as an environment row only: the parent never parses the documented
  // option, so it gets no OPTIONS row here.
  CHECK(out.find("--token") == std::string::npos);
  // Members of the named struct that carry no env door document nothing.
  CHECK(out.find("Never an environment variable.") == std::string::npos);
}

TEST_CASE("reflex::cli: a verb still reads the variables it owns")
{
  const scoped_env workers{"SHARED_WORKERS", "3"};
  const scoped_env token{"SHARED_TOKEN", "secret"};

  const auto [out, err] =
      capture_out_err([] { CHECK_EQ(cli::run(deploy{}, {"deploy"sv, "push"sv}), 0); });
  CHECK(err.empty());
  CHECK_EQ(out, "3 secret\n");
}

TEST_CASE("reflex::cli: a documented variable is never read into the command")
{
  // An unparseable value for a documented-but-unowned variable changes
  // nothing: the runtime never sees the documented list, so it neither reads
  // nor validates it.
  const scoped_env workers{"SHARED_WORKERS", "lots"};

  const auto [out, err] = capture_out_err([] { CHECK_EQ(cli::run(lone{}, {"lone"sv}), 0); });
  CHECK(err.empty());
  CHECK_EQ(out, ".\n");
}

TEST_CASE("reflex::cli: own variables are listed before the documented ones")
{
  const auto [out, err] = capture_out_err([] { cli::run(lone{}, {"lone"sv, "--help"sv}); });

  const auto own = out.find("LONE_HOME");
  const auto doc = out.find("SHARED_WORKERS");
  CHECK(own != std::string::npos);
  CHECK(doc != std::string::npos);
  CHECK(own < doc);
}

TEST_CASE("reflex::cli: a variable both owned and documented is listed once")
{
  const auto [out, err] = capture_out_err([] { cli::run(both{}, {"both"sv, "--help"sv}); });

  CHECK_EQ(count_of(out, "SHARED_WORKERS"), 1);
  CHECK_EQ(count_of(out, "Worker count."), 1);
}

TEST_CASE("reflex::cli: a document_env naming nothing lists nothing")
{
  const auto [out, err] = capture_out_err([] { cli::run(nothing{}, {"nothing"sv, "--help"sv}); });

  CHECK_EQ(count_of(out, "SHARED_WORKERS"), 0);
  CHECK(out.find("ENVIRONMENT VARIABLES") == std::string::npos);
}
