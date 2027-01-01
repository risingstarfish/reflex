#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <chrono>
#include <ratio>
#include <sstream>
#include <string>

using namespace reflex;
using namespace testutils;

namespace
{
struct[[= cli::command{"Every switch spelling a usage line can hold."}]] spellings
{
  [[= cli::option{"-b", "A short spelling on its own."}.flag()]] //
      bool brief = false;

  [[= cli::option{"--verbose", "A long spelling on its own."}.flag()]] //
      bool verbose = false;

  [[= cli::option{"-p,--pair", "Both spellings."}.flag()]] //
      bool pair = false;

  int operator()() const
  {
    return 0;
  }
};

struct[[= cli::command{"Help too long for a single row."}]] longhand
{
  [[= cli::option{
      "--log-level <level>", "Set log verbosity <level>. Valid options are: trace, debug, info, "
                             "notice, warn, or error."}]] int level = 0;

  int operator()() const
  {
    return 0;
  }
};

enum class[[= derive(Parse)]] fuel
{
  petrol,
  diesel
};

struct[[= cli::command{"Options that state their defaults in words."}]] tuned
{
  [[= cli::option{"-j,--threads", "Hashing threads."}.default_text("hardware concurrency")]] //
      int threads = 0;

  [[= cli::option{"-i,--interactive", "Ask before deleting."}.flag().default_text(
      "when a terminal")]] bool interactive = false;

  [[= cli::option{"-f,--fuel", "Fuel to burn."}.default_text(fuel{})]] //
      fuel burn{};

  [[= cli::option{"-d,--depth", "Recursion depth."}.default_text(10)]] //
      int depth = 10;

  [[= cli::option{"-o,--offset", "Score offset."}.default_text(-2)]] //
      int offset = -2;

  [[= cli::option{"-t,--tolerance", "Match tolerance."}.default_text(0.1)]] //
      double tolerance = 0.1;

  [[= cli::option{"-s,--scale", "Scale factor."}.default_text(2.0)]] //
      double scale = 2.0;

  [[= cli::option{"-y,--timeout", "Time to wait."}.default_text(std::chrono::seconds{30})]] //
      std::chrono::seconds timeout{30};

  [[= cli::option{"-c,--backoff", "Delay between retries."}.default_text(
      std::chrono::milliseconds{-250})]] std::chrono::milliseconds backoff{-250};

  [[= cli::option{"-m,--margin", "Slack to leave."}.default_text(
      std::chrono::duration<double, std::milli>{1.5})]] std::chrono::duration<double, std::milli>
      margin{1.5};

  [[= cli::option{"-D,--lease", "Lease length."}.default_text(std::chrono::days{2})]] //
      std::chrono::days lease{2};

  [[= cli::option{"-w,--workers", "Worker count."}]] int workers = 2;

  int operator()() const
  {
    return 0;
  }
};

auto usage_of_tuned(const char** argv, int argc)
{
  int  rc  = -1;
  auto out = capture_out_err([&] { rc = cli::run(tuned{}, argc, argv); }).first;
  return std::pair{rc, out};
}

struct[[= cli::command{"Environment variables that state their defaults."}]] grounded
{
  [[= cli::env{"", "Where the cache lives."}.default_text("~/.cache/grounded")]] //
      std::string cache_dir = "~/.cache/grounded";

  [[= cli::env{"GROUND_LEVEL", "How deep to dig."}.default_text(3)]] //
      int level = 3;

  [[= cli::env{"GROUND_DRY", "Whether to skip the wash."}]] //
      bool dry = false;

  [[= cli::env{"GROUND_GAP", "Spacing between passes."}.default_text(std::chrono::minutes{5})]] //
      std::chrono::minutes gap{5};

  int operator()() const
  {
    return 0;
  }
};

auto usage_of_grounded(const char** argv, int argc)
{
  int  rc  = -1;
  auto out = capture_out_err([&] { rc = cli::run(grounded{}, argc, argv); }).first;
  return std::pair{rc, out};
}

template <cli::configuration config> auto usage_of_width(const char** argv, int argc)
{
  int  rc = -1;
  auto out =
      capture_out_err([&] { rc = cli::run<longhand, config>(longhand{}, argc, argv); }).first;
  return std::pair{rc, out};
}

// The column a row's help text starts at — where its continuations belong.
std::size_t help_col(const std::string& out, std::string_view row)
{
  auto stream = std::istringstream{out};
  for(std::string line; std::getline(stream, line);)
  {
    if(line.starts_with(row))
    {
      return line.find_first_not_of(' ', row.size());
    }
  }
  return std::string::npos;
}

std::size_t widest_line(const std::string& out)
{
  auto        stream = std::istringstream{out};
  std::size_t widest = 0;
  for(std::string line; std::getline(stream, line);)
  {
    if(line.size() > widest)
    {
      widest = line.size();
    }
  }
  return widest;
}

auto usage_of(const char** argv, int argc)
{
  int  rc  = -1;
  auto out = capture_out_err([&] { rc = cli::run(spellings{}, argc, argv); }).first;
  return std::pair{rc, out};
}

bool has_row(const std::string& out, std::string_view switches, std::string_view help)
{
  auto       ss   = std::istringstream{out};
  const auto head = "  " + std::string{switches} + " ";
  for(std::string line; std::getline(ss, line);)
  {
    if(line.starts_with(head) and line.ends_with(help))
    {
      return true;
    }
  }
  return false;
}
} // namespace

TEST_CASE("reflex::cli: usage names the program, not the path it was found at")
{
  const char* argv[]   = {"/opt/somewhere/spellings", "--help"};
  const auto [rc, out] = usage_of(argv, 2);
  CHECK_EQ(rc, 0);
  CHECK_NE(out.find("USAGE: spellings"), std::string::npos);
  CHECK_EQ(out.find("/opt/somewhere"), std::string::npos);
}

TEST_CASE("reflex::cli: a bare name is left alone")
{
  const char* argv[]   = {"spellings", "--help"};
  const auto [rc, out] = usage_of(argv, 2);
  CHECK_EQ(rc, 0);
  CHECK_NE(out.find("USAGE: spellings"), std::string::npos);
}

TEST_CASE("reflex::cli: each switch spelling gets its own usage row")
{
  const char* argv[]   = {"spellings", "--help"};
  const auto [rc, out] = usage_of(argv, 2);
  CHECK_EQ(rc, 0);
  CHECK(has_row(out, "-b", "A short spelling on its own."));
  CHECK(has_row(out, "--verbose", "A long spelling on its own."));
  CHECK(has_row(out, "-p, --pair", "Both spellings."));
}

TEST_CASE("reflex::cli: the configured width folds help into what the name column leaves")
{
  const char* argv[]   = {"longhand", "--help"};
  const auto [rc, out] = usage_of_width<cli::configuration{.max_width = 60}>(argv, 2);
  CHECK_EQ(rc, 0);

  // The sentence is longer than the terminal leaves beside the switch, so it
  // continues on the next row rather than running off the right edge.
  CHECK(has_row(out, "--log-level <level>", "Set log verbosity <level>. Valid"));

  // A continuation lands under the help above it, not a space further in.
  const auto col = help_col(out, "  --log-level <level>");
  CHECK_NE(col, std::string::npos);
  CHECK_NE(
      out.find("\n" + std::string(col, ' ') + "options are: trace, debug, info,"),
      std::string::npos);
  CHECK_LE(widest_line(out), 60);
}

TEST_CASE("reflex::cli: help folds at the default width when the command names none")
{
  const char* argv[]   = {"longhand", "--help"};
  const auto [rc, out] = usage_of_width<cli::configuration{}>(argv, 2);
  CHECK_EQ(rc, 0);

  CHECK_LE(widest_line(out), cli::default_max_width);
  CHECK_NE(out.find("Set log verbosity <level>. Valid options are:"), std::string::npos);
}

TEST_CASE("reflex::cli: a width of zero leaves help unfolded")
{
  const char* argv[]   = {"longhand", "--help"};
  const auto [rc, out] = usage_of_width<cli::configuration{.max_width = 0}>(argv, 2);
  CHECK_EQ(rc, 0);

  CHECK(has_row(
      out, "--log-level <level>",
      "Set log verbosity <level>. Valid options are: trace, debug, info, notice, warn, or error."));
  CHECK_GT(widest_line(out), cli::default_max_width);
}

TEST_CASE("reflex::cli: an option that states its default prints it in words")
{
  const char* argv[]   = {"tuned", "--help"};
  const auto [rc, out] = usage_of_tuned(argv, 2);
  CHECK_EQ(rc, 0);

  // A zero standing for the machine's concurrency could not name itself.
  CHECK(has_row(out, "-j, --threads", "Hashing threads. (default: hardware concurrency)"));
  // A flag carries no value, yet its default is still worth saying.
  CHECK(has_row(out, "-i, --interactive", "Ask before deleting. (default: when a terminal)"));
  // A value states itself: an enumerator by name, a number in decimal.
  CHECK(has_row(out, "-f, --fuel", "Fuel to burn. (default: petrol)"));
  CHECK(has_row(out, "-d, --depth", "Recursion depth. (default: 10)"));
  CHECK(has_row(out, "-o, --offset", "Score offset. (default: -2)"));
  // A float states its shortest digits; a whole-number float keeps a ".0" so it
  // does not read as an integer.
  CHECK(has_row(out, "-t, --tolerance", "Match tolerance. (default: 0.1)"));
  CHECK(has_row(out, "-s, --scale", "Scale factor. (default: 2.0)"));
  // A duration states itself the way the option parser reads it back: a count
  // and the unit's short name. A period the parser has no word for prints as a
  // bare count, which it reads in the member's own units.
  CHECK(has_row(out, "-y, --timeout", "Time to wait. (default: 30s)"));
  CHECK(has_row(out, "-c, --backoff", "Delay between retries. (default: -250ms)"));
  CHECK(has_row(out, "-m, --margin", "Slack to leave. (default: 1.5ms)"));
  CHECK(has_row(out, "-D, --lease", "Lease length. (default: 2d)"));
  // An option that states none prints no default, initializer or not.
  CHECK(has_row(out, "-w, --workers", "Worker count."));
}

TEST_CASE("reflex::cli: an environment variable that states its default prints it too")
{
  const char* argv[]   = {"grounded", "--help"};
  const auto [rc, out] = usage_of_grounded(argv, 2);
  CHECK_EQ(rc, 0);

  // The same words an option states, a variable states: a sentence, an
  // enumerator, a number — and a variable that states none says nothing.
  CHECK(has_row(out, "CACHE_DIR", "Where the cache lives. (default: ~/.cache/grounded)"));
  CHECK(has_row(out, "GROUND_LEVEL", "How deep to dig. (default: 3)"));
  CHECK(has_row(out, "GROUND_DRY", "Whether to skip the wash."));
  CHECK(has_row(out, "GROUND_GAP", "Spacing between passes. (default: 5min)"));
}
