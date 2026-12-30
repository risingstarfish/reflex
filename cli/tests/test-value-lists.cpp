#include <doctest/doctest.h>

#include <reflex/cli.hpp>
#include <testutils.hpp>

#include <expected>
#include <string>
#include <vector>

using namespace reflex;
using namespace testutils;
using namespace std::string_view_literals;

namespace
{
std::vector<int> collected_options{};

struct[[= cli::command{"An option that parses and repeats."}]] numbers
{
  [[= cli::option{"-n,--number", "A number, repeatable."}]] //
  std::vector<int> values{};

  int operator()() const
  {
    collected_options = values;
    return 0;
  }
};

std::vector<int> collected_arguments{};

struct[[= cli::command{"A trailing argument that parses and repeats."}]] tally
{
  [[= cli::argument{"Numbers to add up."}]] //
  std::vector<int> values{};

  int operator()() const
  {
    collected_arguments = values;
    return 0;
  }
};

auto run_numbers(std::initializer_list<std::string_view> args)
{
  int  rc       = -1;
  auto captured = capture_out_err([&] { rc = cli::run(numbers{}, args); });
  return std::pair{rc, captured.second};
}

auto run_tally(std::initializer_list<std::string_view> args)
{
  int  rc       = -1;
  auto captured = capture_out_err([&] { rc = cli::run(tally{}, args); });
  return std::pair{rc, captured.second};
}

std::vector<std::string> collected_exts{};

struct[[= cli::command{"An option that splits its value into elements."}]] exts
{
  [[= cli::option{"-e,--ext", "Extensions, semicolon separated."}
          .separated_by(';')]] //
  std::vector<std::string> values{};

  int operator()() const
  {
    collected_exts = values;
    return 0;
  }
};

std::vector<int> collected_ports{};

std::expected<void, std::string_view> big_port(int port)
{
  if(port < 1024)
  {
    return std::unexpected("port must be 1024 or above");
  }
  return {};
}

struct[[= cli::command{"A split option whose elements are validated."}]] ports
{
  [[= cli::option{"-p,--port", "Ports, comma separated."}
          .separated_by(','),
      = cli::validate{^^big_port}]] //
  std::vector<int> values{};

  int operator()() const
  {
    collected_ports = values;
    return 0;
  }
};

auto run_exts(std::initializer_list<std::string_view> args)
{
  int  rc       = -1;
  auto captured = capture_out_err([&] { rc = cli::run(exts{}, args); });
  return std::pair{rc, captured.second};
}

auto run_ports(std::initializer_list<std::string_view> args)
{
  int  rc       = -1;
  auto captured = capture_out_err([&] { rc = cli::run(ports{}, args); });
  return std::pair{rc, captured.second};
}
} // namespace

TEST_CASE("reflex::cli: a repeatable option parses every value it is given")
{
  collected_options.clear();
  const auto [rc, err] = run_numbers({"numbers"sv, "-n"sv, "1"sv, "--number"sv, "2"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(collected_options, std::vector{1, 2});
}

TEST_CASE("reflex::cli: a repeatable option refuses a value that does not parse")
{
  const auto [rc, err] = run_numbers({"numbers"sv, "-n"sv, "1"sv, "-n"sv, "two"sv});
  CHECK_NE(rc, 0);
  CHECK_NE(err.find("invalid value for option"), std::string::npos);
}

TEST_CASE("reflex::cli: a trailing argument parses every value it is given")
{
  collected_arguments.clear();
  const auto [rc, err] = run_tally({"tally"sv, "3"sv, "4"sv, "5"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(collected_arguments, std::vector{3, 4, 5});
}

TEST_CASE("reflex::cli: a trailing argument refuses a value that does not parse")
{
  const auto [rc, err] = run_tally({"tally"sv, "3"sv, "four"sv});
  CHECK_NE(rc, 0);
  CHECK_NE(err.find("invalid argument value"), std::string::npos);
}

TEST_CASE("reflex::cli: an empty element of argv is skipped rather than parsed")
{
  SUBCASE("around an option")
  {
    collected_options.clear();
    const auto [rc, err] = run_numbers({"numbers"sv, ""sv, "-n"sv, "8"sv, ""sv});
    CHECK_EQ(rc, 0);
    CHECK(err.empty());
    CHECK_EQ(collected_options, std::vector{8});
  }
  SUBCASE("around a trailing argument")
  {
    collected_arguments.clear();
    const auto [rc, err] = run_tally({"tally"sv, ""sv, "6"sv, ""sv, "7"sv});
    CHECK_EQ(rc, 0);
    CHECK(err.empty());
    CHECK_EQ(collected_arguments, std::vector{6, 7});
  }
}

TEST_CASE("reflex::cli: a separated option splits one value into elements")
{
  collected_exts.clear();
  const auto [rc, err] = run_exts({"exts"sv, "-e"sv, "jpg;png;gif"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(collected_exts, std::vector<std::string>{"jpg", "png", "gif"});
}

TEST_CASE("reflex::cli: a separated option composes with repeating")
{
  collected_exts.clear();
  const auto [rc, err] = run_exts({"exts"sv, "-e"sv, "jpg"sv, "--ext"sv, "png;gif"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(collected_exts, std::vector<std::string>{"jpg", "png", "gif"});
}

TEST_CASE("reflex::cli: a separated option keeps a value without the separator whole")
{
  collected_exts.clear();
  const auto [rc, err] = run_exts({"exts"sv, "-e"sv, "jpg"sv});
  CHECK_EQ(rc, 0);
  CHECK(err.empty());
  CHECK_EQ(collected_exts, std::vector<std::string>{"jpg"});
}

TEST_CASE("reflex::cli: a separated option drops empty pieces")
{
  SUBCASE("a doubled or trailing separator names nothing")
  {
    collected_exts.clear();
    const auto [rc, err] = run_exts({"exts"sv, "-e"sv, "jpg;;png;"sv});
    CHECK_EQ(rc, 0);
    CHECK(err.empty());
    CHECK_EQ(collected_exts, std::vector<std::string>{"jpg", "png"});
  }
  SUBCASE("an empty value fills nothing")
  {
    collected_exts.clear();
    const auto [rc, err] = run_exts({"exts"sv, "-e"sv, ""sv});
    CHECK_EQ(rc, 0);
    CHECK(err.empty());
    CHECK(collected_exts.empty());
  }
}

TEST_CASE("reflex::cli: a separated option parses and validates each element")
{
  SUBCASE("elements that pass are stored")
  {
    collected_ports.clear();
    const auto [rc, err] = run_ports({"ports"sv, "-p"sv, "8080,9090"sv});
    CHECK_EQ(rc, 0);
    CHECK(err.empty());
    CHECK_EQ(collected_ports, std::vector{8080, 9090});
  }
  SUBCASE("an element that does not parse is refused")
  {
    const auto [rc, err] = run_ports({"ports"sv, "-p"sv, "8080,two"sv});
    CHECK_NE(rc, 0);
    CHECK_NE(err.find("invalid value for option"), std::string::npos);
  }
  SUBCASE("an element the validator refuses is refused")
  {
    const auto [rc, err] = run_ports({"ports"sv, "-p"sv, "8080,99"sv});
    CHECK_NE(rc, 0);
    CHECK_NE(err.find("invalid value for option"), std::string::npos);
    CHECK_NE(err.find("port must be 1024 or above"), std::string::npos);
  }
}
