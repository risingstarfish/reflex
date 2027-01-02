/** @file
 * @brief parsing a command line into an annotated command
 *
 * A command is a struct whose members are annotated, or a function whose
 * parameters are. Both are driven by `cli::run`.
 *
 * @code
 * struct[[= cli::command{"Print a message."}]] echo
 * {
 *   [[= cli::argument{"What to print."}]] std::string message;
 *   [[= cli::option{"-r,--repeat", "How many times."}]] int repeat = 1;
 *
 *   int operator()() const { ...; return 0; }
 * };
 *
 * int main(int argc, const char** argv) { return cli::run(echo{}, argc, argv); }
 * @endcode
 *
 * @code
 * [[= cli::command{"Print a message."}]]
 * int echo([[= cli::argument{"What to print."}]] std::string message,
 *          [[= cli::option{"-r,--repeat", "How many times."}]] int repeat)
 * { ...; return 0; }
 *
 * int main(int argc, const char** argv) { return cli::run<^^echo>(argc, argv); }
 * @endcode
 *
 * A function command is parsed by describing its parameters as the members of a
 * synthesized aggregate and running the ordinary parser on that, so a
 * diagnostic naming a type nobody wrote is naming those parameters. Anything
 * callable works the same way: a lambda, capturing or not, a function object
 * type, and a function all reduce to one function whose parameters are read.
 *
 * A sub-command is a nested struct, or a member function annotated the same
 * way. A member function is called on the command that declares it, so the
 * parent's options are in scope without carrying a reference back to it.
 *
 * @code
 * struct[[= cli::command{"Git-like tool."}]] git
 * {
 *   [[= cli::option{"-v,--verbose", "Verbose output."}]] int verbose = 0;
 *
 *   [[= cli::command{"Commit staged changes."}]]
 *   int commit([[= cli::argument{"Commit message."}]] std::string message)
 *   { ...; return 0; }   // verbose is readable here
 * };
 * @endcode
 *
 * **A member function sub-command is always a leaf.** Its parameters become an
 * aggregate, and an aggregate holds no sub-commands, so a command that has
 * sub-commands of its own has to be a nested struct. A parameter that would
 * become a sub-command is refused rather than silently ignored.
 *
 * A parent's options are parsed before the descent, so they have to be written
 * before the sub-command name: `git -v commit "msg"`, not `git commit -v "msg"`.
 * This is what nested struct sub-commands already do and is not specific to
 * member functions.
 *
 * Two further limits on a member function sub-command: it has to be public,
 * because the parser reaches it from outside, and two members are refused when
 * they share the name the command line types, because only the first could be
 * reached — which is about more than the identifier, since a name spelled with
 * the reserved-word mark sheds it. A member function *template* cannot be one
 * at all and cannot be diagnosed either: annotations_of accepts a function but
 * not a function template, and throws on one, so an annotated member function
 * template is simply not seen.
 *
 * The help listing sections options with marker members: a
 * `static constexpr cli::section` declared between options titles the options
 * that follow it, until the next marker. Options before the first marker
 * print untitled. A built-in the parser appends (`--help`, the completion
 * pair) joins the last declared section, so a command that cares where they
 * print declares them itself, at the spot it wants them. A `cli::section`
 * member that is not `static constexpr` is refused rather than silently
 * turned into dead storage.
 *
 * What a function command cannot do:
 *  - **carry a defaulted parameter.** There is nowhere to put the default, and
 *    it would silently become a value-initialized member. Write
 *    `std::optional<T>`, which the parser already treats as optional.
 *  - **take a reference parameter.** A command line has nothing to bind it to.
 *  - **hold sub-commands.** A sub-command is a member the parser descends into
 *    and calls, and a parameter is not something to descend into. Sub-commands
 *    are struct only, and a parameter that would become one is refused.
 *  - **be a generic lambda,** or anything else whose call operator is a
 *    template. There are no parameter types to build members from until it is
 *    substituted.
 *  - **return something other than void or a type convertible to int.** What a
 *    command returns is what the process returns.
 */
#pragma once

#ifndef REFLEX_EXPORT
#define REFLEX_EXPORT
#endif

#ifndef REFLEX_MODULE
#include <reflex/constant.hpp>
#include <reflex/core.hpp>
#include <reflex/enum.hpp>
#include <reflex/heapless/vector.hpp>

#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <iostream>
#include <limits>
#endif

REFLEX_EXPORT namespace reflex::cli
{
  enum class[[= derive(Format)]] completion_type
  {
    plain, // simple completion with no description
    dir,   // complete with directories
    file   // complete with files
  };

  template <typename Value, typename Description> struct completion_item
  {
    using value_type       = Value;
    using description_type = Description;

    completion_type  type = completion_type::plain;
    value_type       value;
    description_type description;

    void print() const
    {
      std::print("{}\n{}\n{}\n", type, value, description);
    }
  };

  struct completion_config
  {
    bool            enabled           = true;
    std::meta::info word_vector       = ^^std::vector<std::string_view>;
    std::meta::info completion_vector = ^^std::vector<completion_item<std::string, std::string>>;
  };

  /** @brief the width a usage message keeps to when the command asks for none
   */
  inline constexpr std::size_t default_max_width = 80;

  struct configuration
  {
    completion_config completion{};
    std::size_t       max_width = default_max_width;
  };

  template <configuration config = {}>
  using word_vector = typename[:config.completion.word_vector:];

  template <configuration config = {}>
  using completion_vector = typename[:config.completion.completion_vector:];

  template <configuration config = {}>
  using completion = typename completion_vector<config>::value_type;

  struct argument
  {
    reflex::constant_string help = "";
  };

  /** @brief a title for the options declared after it
   *
   * Declared as a `static constexpr` member between options, a marker titles
   * every option until the next marker in the help listing. Titles carry no
   * spacing; the printer owns blank lines.
   */
  struct section
  {
    reflex::constant_string title = "";
  };

  /** @brief the decimal spelling of @p value, assembled rather than formatted:
   *  std::format is not a constant expression under libstdc++.
   */
  consteval std::string number_text(std::integral auto value)
  {
    using V = std::remove_cvref_t<decltype(value)>;
    using U = std::make_unsigned_t<V>;

    std::string out;
    const bool  negative  = std::signed_integral<V> and value < 0;
    auto        magnitude = static_cast<U>(value);
    if(negative)
    {
      magnitude = U{0} - magnitude;
    }
    do
    {
      out.insert(out.begin(), static_cast<char>('0' + static_cast<int>(magnitude % 10)));
      magnitude /= 10;
    } while(magnitude != 0);
    if(negative)
    {
      out.insert(out.begin(), '-');
    }
    return out;
  }

  /** @brief sign of @p A * 2^@p a2 * 5^@p a5 - @p B * 2^@p b2 * 5^@p b5, exact.
   *
   * The powers are gathered to one side so the comparison is a plain integer
   * one. The caller keeps the exponents inside the band where the gathered
   * products stay below 2^128.
   */
  constexpr int cmp_scaled(std::uint64_t A, int a2, int a5, std::uint64_t B, int b2, int b5)
  {
    using u128 = unsigned __int128;
    int  d2    = a2 - b2;
    int  d5    = a5 - b5;
    u128 left  = A;
    u128 right = B;
    for(int i = 0; i < d5; ++i)
    {
      left *= 5;
    }
    for(int i = 0; i < -d5; ++i)
    {
      right *= 5;
    }
    if(d2 >= 0)
    {
      left <<= d2;
    }
    else
    {
      right <<= -d2;
    }
    return left < right ? -1 : left > right ? 1 : 0;
  }

  /** @brief round @p mant * 2^@p a * 5^@p b to the nearest integer, half away
   *  from zero, exact within the same 2^128 band as cmp_scaled.
   */
  constexpr std::uint64_t round_scaled(std::uint64_t mant, int a, int b)
  {
    using u128 = unsigned __int128;
    u128 num   = mant;
    u128 den   = 1;
    for(int i = 0; i < b; ++i)
    {
      num *= 5;
    }
    for(int i = 0; i < -b; ++i)
    {
      den *= 5;
    }
    if(a >= 0)
    {
      num <<= a;
    }
    else
    {
      den <<= -a;
    }
    u128 q = num / den;
    u128 r = num % den;
    if(r * 2 >= den)
    {
      ++q;
    }
    return static_cast<std::uint64_t>(q);
  }

  constexpr std::string digits_text(std::uint64_t v, int radix)
  {
    static constexpr char hex[] = "0123456789abcdef";
    if(v == 0)
    {
      return "0";
    }
    std::string s;
    while(v != 0)
    {
      s.insert(s.begin(), hex[static_cast<int>(v % radix)]);
      v /= static_cast<std::uint64_t>(radix);
    }
    return s;
  }

  /** @brief the shortest decimal spelling of @p value that reads back as the
   *  identical float, assembled digit by digit (std::format and std::to_chars
   *  are not constant expressions for floating point under libstdc++).
   *
   * A value that lands on a whole number keeps a ".0" so a float never reads
   * as an integer. This assumes binary IEEE-754 float/double; magnitudes past
   * what the __int128 exact path can hold (~1e-16..1e22) fall back to an exact
   * hexadecimal float, which round-trips for every finite value.
   */
  template <std::floating_point F> consteval std::string number_text(F value)
  {
    static_assert(
        std::numeric_limits<F>::is_iec559
            and std::numeric_limits<F>::radix
            == 2
            and (sizeof(F) == 4 or sizeof(F) == 8),
        "number_text needs a binary32 or binary64 float");

    if(value != value)
    {
      return "nan";
    }
    bool neg = value < F(0);
    F    av  = neg ? -value : value;
    if(av == F(0))
    {
      return neg ? std::string{"-0.0"} : std::string{"0.0"};
    }
    if(not(av <= std::numeric_limits<F>::max()))
    {
      return neg ? std::string{"-inf"} : std::string{"inf"};
    }

    using Bits = std::conditional_t<sizeof(F) == 4, std::uint32_t, std::uint64_t>;
    Bits bits  = std::bit_cast<Bits>(av);
    int  MB    = (sizeof(F) == 4) ? 23 : 52;
    int  EB    = (sizeof(F) == 4) ? 8 : 11;
    int  bias  = (1 << (EB - 1)) - 1;
    Bits frac  = bits & ((Bits{1} << MB) - 1);
    int  raw_e = static_cast<int>((bits >> MB) & ((Bits{1} << EB) - 1));

    std::uint64_t mant; // significand with its leading bit
    int           e2;   // value == mant * 2^e2, exactly
    if(raw_e == 0)
    {
      mant = frac;
      e2   = 1 - bias - MB;
    }
    else
    {
      mant = static_cast<std::uint64_t>(frac) | (std::uint64_t{1} << MB);
      e2   = raw_e - bias - MB;
    }

    // floor(log10 av): scale a copy by tens to a rough decade, then nudge it
    // exact. The band is chosen so cmp/round stay below 2^128; outside it the
    // exact path would overflow, so fall back to hex before touching those.
    auto hex_text = [&] {
      std::string out = neg ? "-0x" : "0x";
      out += digits_text(mant, 16);
      out += 'p';
      out += e2 < 0 ? "-" : "";
      out += digits_text(static_cast<std::uint64_t>(e2 < 0 ? -e2 : e2), 10);
      return out;
    };

    int    E = 0;
    double d = static_cast<double>(av);
    while(d >= 10.0)
    {
      d *= 0.1;
      ++E;
    }
    while(d < 1.0)
    {
      d *= 10.0;
      --E;
    }
    if(E < -15 or E > 21)
    {
      return hex_text();
    }
    while(cmp_scaled(mant, e2, 0, 1, E + 1, E + 1) >= 0) // av >= 10^(E+1)
    {
      ++E;
    }
    while(cmp_scaled(mant, e2, 0, 1, E, E) < 0) // av <  10^E
    {
      --E;
    }
    if(E < -16 or E > 22)
    {
      return hex_text();
    }

    // The shortest digits are the fewest that fall inside av's rounding
    // interval — the open range between its two neighbours, with the ties at
    // each end resolving to the even significand.
    bool          even        = (mant & 1) == 0;
    int           max_d       = (sizeof(F) == 4) ? 9 : 17;
    std::uint64_t best_digits = 0;
    int           best_k      = 0;
    for(int n = 1; n <= max_d; ++n)
    {
      int           s  = n - 1 - E;
      std::uint64_t dn = round_scaled(mant, e2 + s, s);
      int           k  = E - n + 1; // the value is dn * 10^k
      int           lo = cmp_scaled(dn, k, k, 2 * mant - 1, e2 - 1, 0);
      int           hi = cmp_scaled(dn, k, k, 2 * mant + 1, e2 - 1, 0);
      if((lo > 0 or (lo == 0 and even)) and (hi < 0 or (hi == 0 and even)))
      {
        best_digits = dn;
        best_k      = k;
        break;
      }
    }

    // A value just under a decade rounds up to 10^n, leaving a trailing zero
    // that only marks the decade; drop it and widen the scale to match.
    std::string ds = digits_text(best_digits, 10);
    while(ds.size() > 1 and ds.back() == '0')
    {
      ds.pop_back();
      ++best_k;
    }

    std::string out;
    if(neg)
    {
      out += '-';
    }
    if(best_k >= 0)
    {
      out += ds;
      out.append(static_cast<std::size_t>(best_k), '0');
      out += ".0";
    }
    else if(int dot = static_cast<int>(ds.size()) + best_k; dot <= 0)
    {
      out += "0.";
      out.append(static_cast<std::size_t>(-dot), '0');
      out += ds;
    }
    else
    {
      out += ds.substr(0, static_cast<std::size_t>(dot));
      out += '.';
      out += ds.substr(static_cast<std::size_t>(dot));
    }
    return out;
  }

  template <duration_c D> consteval std::string duration_text(D value)
  {
    static_assert(
        std::integral<typename D::rep> or std::floating_point<typename D::rep>,
        "duration_text needs a duration whose rep is integral or floating");

    // The period is matched against the standard durations' own periods — a
    // period is a ratio, never a duration type, so `same_as<P, seconds>` would
    // match nothing. The words must be the ones the duration parser accepts:
    // what the help prints has to read back as the value it names.
    constexpr std::string_view suffix = []() consteval noexcept {
      using P = typename D::period;
      if constexpr(std::same_as<P, std::chrono::nanoseconds::period>)
      {
        return "ns";
      }
      else if constexpr(std::same_as<P, std::chrono::microseconds::period>)
      {
        return "us";
      }
      else if constexpr(std::same_as<P, std::chrono::milliseconds::period>)
      {
        return "ms";
      }
      else if constexpr(std::same_as<P, std::chrono::seconds::period>)
      {
        return "s";
      }
      else if constexpr(std::same_as<P, std::chrono::minutes::period>)
      {
        return "min";
      }
      else if constexpr(std::same_as<P, std::chrono::hours::period>)
      {
        return "h";
      }
      else if constexpr(std::same_as<P, std::chrono::days::period>)
      {
        return "d";
      }
      else if constexpr(std::same_as<P, std::chrono::weeks::period>)
      {
        return "w";
      }
      else if constexpr(std::same_as<P, std::chrono::months::period>)
      {
        return "mo";
      }
      else if constexpr(std::same_as<P, std::chrono::years::period>)
      {
        return "y";
      }
      else
      {
        return "";
      }
    }();

    return number_text(value.count()) + suffix;
  }

  consteval std::string value_text(auto value)
  {
    using V = std::remove_cvref_t<decltype(value)>;
    if constexpr(enum_c<V>)
    {
      return std::string{enum_value_name(value)};
    }
    else if constexpr(std::same_as<V, bool>)
    {
      return value ? std::string{"true"} : std::string{"false"};
    }
    else if constexpr(duration_c<V>)
    {
      return duration_text(value);
    }
    else if constexpr(std::integral<V> or std::floating_point<V>)
    {
      return number_text(value);
    }
    else
    {
      return {};
    }
  }

  struct env
  {
    reflex::constant_string variable = "";
    reflex::constant_string help     = "";

    const std::string_view* shown_default =
        nullptr; // default in the words help prints when the variable states one

    const std::string_view* deprecation = nullptr;

    consteval env& deprecate(reflex::constant_string msg)
    {
      deprecation = &msg.get();
      return *this;
    }

    consteval bool is_deprecated() const
    {
      return deprecation != nullptr;
    }

    consteval std::string_view deprecation_message() const
    {
      return deprecation ? *deprecation : std::string_view{};
    }

    consteval env& default_text(reflex::constant_string text)
    {
      shown_default = &text.get();
      return *this;
    }

    consteval env& default_text(const char* text)
    {
      return default_text(reflex::constant_string{std::string_view{text}});
    }

    template <enum_c E> consteval env& default_text(E value)
    {
      return default_text(reflex::constant_string{enum_value_name(value)});
    }

    consteval env& default_text(bool value)
    {
      return default_text(reflex::constant_string{std::string_view{value ? "true" : "false"}});
    }

    template <std::integral T>
      requires(not std::same_as<std::remove_cvref_t<T>, bool>)
    consteval env& default_text(T value)
    {
      return default_text(reflex::constant_string{number_text(value)});
    }

    template <std::floating_point F> consteval env& default_text(F value)
    {
      return default_text(reflex::constant_string{number_text(value)});
    }

    template <duration_c D> consteval env& default_text(D value)
    {
      return default_text(reflex::constant_string{duration_text(value)});
    }
  };

  /** @brief the switches spelling split into short and long form
   *
   * A comma puts the short form first and the long second; a side left
   * empty matches nothing, which is how an option spelled with one switch
   * works. Without a comma the leading `--` says the long form — the check
   * reads the front rather than a fixed index, so an empty or single
   * character spelling answers empty instead of reading past the end.
   */
  constexpr std::tuple<std::string_view, std::string_view> split_switches(std::string_view switches)
  {
    static constexpr auto npos  = std::string_view::npos;
    std::string_view      view  = switches;
    auto                  comma = view.find(',');

    if(comma != npos)
    {
      return {view.substr(0, comma), view.substr(comma + 1)};
    }
    if(view.starts_with("--"))
    {
      return {"", view};
    }
    return {view, ""};
  }

  struct option
  {
    reflex::constant_string switches      = "";
    reflex::constant_string help          = "";
    const std::string_view* shown_default = nullptr;

    const std::string_view* deprecation = nullptr;

    bool is_flag    = false;
    bool is_counter = false;
    char separator  = '\0'; // splits one value into elements, containers only

    consteval option& deprecate(reflex::constant_string msg)
    {
      deprecation = &msg.get();
      return *this;
    }

    consteval bool is_deprecated() const
    {
      return deprecation != nullptr;
    }

    consteval std::string_view deprecation_message() const
    {
      return deprecation ? *deprecation : std::string_view{};
    }

    consteval option& flag()
    {
      is_flag = true;
      return *this;
    }

    consteval option& counter()
    {
      is_flag    = true;
      is_counter = true;
      return *this;
    }

    consteval option& separated_by(char sep)
    {
      separator = sep;
      return *this;
    }

    consteval option& default_text(reflex::constant_string text)
    {
      shown_default = &text.get();
      return *this;
    }

    consteval option& default_text(const char* text)
    {
      return default_text(reflex::constant_string{std::string_view{text}});
    }

    template <enum_c E> consteval option& default_text(E value)
    {
      return default_text(reflex::constant_string{enum_value_name(value)});
    }

    consteval option& default_text(bool value)
    {
      return default_text(reflex::constant_string{std::string_view{value ? "true" : "false"}});
    }

    template <std::integral T>
      requires(not std::same_as<std::remove_cvref_t<T>, bool>)
    consteval option& default_text(T value)
    {
      return default_text(reflex::constant_string{number_text(value)});
    }

    template <std::floating_point F> consteval option& default_text(F value)
    {
      return default_text(reflex::constant_string{number_text(value)});
    }

    template <duration_c D> consteval option& default_text(D value)
    {
      return default_text(reflex::constant_string{duration_text(value)});
    }
  };

  template <typename T>
    requires(std::is_default_constructible_v<T> && std::is_move_constructible_v<T>)
  struct alias
  {
    reflex::constant_string switches = "";
    reflex::constant_string help     = "";
    T                       value    = {}; // value assigned if switch is detected

    const std::string_view* deprecation = nullptr;

    consteval alias() = default;

    consteval alias(reflex::constant_string sw, reflex::constant_string h, T t)
        : switches{sw}, help{h}, value{std::move(t)}
    {}

    consteval alias(reflex::constant_string sw, reflex::constant_string h)
        : switches{sw}, help{h}, value{true}
    {}

    consteval alias& deprecate(reflex::constant_string msg)
    {
      deprecation = &msg.get();
      return *this;
    }

    consteval bool is_deprecated() const
    {
      return deprecation != nullptr;
    }

    consteval std::string_view deprecation_message() const
    {
      return deprecation ? *deprecation : std::string_view{};
    }
  };

  alias(reflex::constant_string, reflex::constant_string) -> alias<bool>;

  struct command
  {
    reflex::constant_string help = "";

    const std::string_view* deprecation = nullptr;

    consteval command& deprecate(reflex::constant_string msg)
    {
      deprecation = &msg.get();
      return *this;
    }

    consteval bool is_deprecated() const
    {
      return deprecation != nullptr;
    }

    consteval std::string_view deprecation_message() const
    {
      return deprecation ? *deprecation : std::string_view{};
    }
  };

  /** @brief a check a parsed value, or the finished command, has to pass
   *
   * Attached to an option or argument member, the named callable runs after
   * the value parsed and before the command stores it. A type may carry one
   * too, which reaches every member of that type.
   *
   * @code
   * [[= cli::option{"-p,--port", "Port."}, = cli::validate{^^port_ok}]] int port;
   * struct[[= cli::command{"..."}, = cli::validate{^^sizes_ok}]] cmd { ... };
   * @endcode
   */
  struct validate
  {
    std::meta::info validator = meta::null;
  };

  /** @brief name an option struct whose variables this command documents
   *
   * A command carries only the environment it owns, so a parent that shares its
   * variables with every sub-command through a base lists none of them in its
   * own help. Marking a static member with this annotation names an option
   * struct whose variables are then listed here too. It is a help affordance
   * alone: the named members are not parsed and the environment is never read
   * into them, because the runtime never sees this list.
   */
  struct document_env
  {
    std::meta::info envs = meta::null;
  };

  namespace detail
  {

  extern "C++" int install_completion(std::string_view executable, std::string_view shell);
  extern "C++" int emit_completion(std::string_view executable, std::string_view shell);

  [[= option{"--help", "Print this message and exit."}.flag()]] constexpr bool help_option{false};

  [[= option{"--version", "Print the version and exit."}.flag()]] constexpr bool version_option{
      false};

  [[= option{"--install-completion", "Install shell completion."}
          .flag()]] constexpr bool install_completion_option{false};

  [[= option{"--show-completion", "Show shell completion."}
          .flag()]] constexpr bool show_completion_option{false};

  /** @brief the prefix marking a member name as the spelling of a C++ reserved word
   *
   * No member can be named `import`, so the prefix is the spelling that
   * reaches the source. It marks the member and is never part of the name on
   * the command line: `_cli_import` is displayed, matched, and completed as
   * `import`.
   */
  inline constexpr std::string_view keyword_prefix = "_cli_";

  /** @brief @p name with @p keyword_prefix cleaved off, when it carries one
   *
   * Deliberately free of diagnostics, and so usable on a name read out of a
   * reflection at run time, where a marked name has already been refused at the
   * declaration that carried it. What is left when the mark names nothing is the
   * empty string, which no caller can match: refuse_empty_keyword_name is where
   * that gets caught.
   */
  constexpr std::string_view without_keyword_prefix(std::string_view name)
  {
    return name.starts_with(keyword_prefix) ? name.substr(keyword_prefix.size()) : name;
  }

  /** @brief refuse a command line name that @p keyword_prefix left empty
   *
   * A marked name holding nothing past the prefix names nothing the command line
   * could ever type, so it is refused rather than left to match the empty string.
   */
  consteval void refuse_empty_keyword_name(std::string_view name, std::source_location loc)
  {
    const_assert(
        not name.empty(), "'_cli_' names nothing, give the command line the rest of the name", loc);
  }

  /** @brief the name @p mem carries on the command line
   *
   * Kebab-cased, and with the reserved-word prefix cleaved off: the identifier
   * is the C++ spelling, this is the CLI one.
   */
  consteval std::string_view display_name_of(std::meta::info mem)
  {
    const auto name = without_keyword_prefix(identifier_of(mem));
    refuse_empty_keyword_name(name, source_location_of(mem));
    return constant_string{caseconv::to_kebab_case(name)};
  }

  template <typename Self, typename AnnotationT> struct base_info
  {
    std::meta::info member;

    using annotation_type = AnnotationT;
    annotation_type const& annotation;

    static consteval annotation_type const& __get_annotation(std::meta::info mem)
    {
      static constexpr annotation_type empty;
      try
      {
        return meta::annotation_value_of_with<annotation_type>(mem);
      }
      catch(std::meta::exception const&)
      {
        try
        {
          return meta::annotation_value_of_with<annotation_type>(type_of(mem));
        }
        catch(std::meta::exception const&)
        {
          return empty;
        }
      }
    }

    consteval base_info(std::meta::info mem) : member{mem}, annotation{__get_annotation(mem)}
    {
      if constexpr(requires { annotation.deprecation; })
      {
        const_assert(
            annotation.deprecation == nullptr or not(*annotation.deprecation).empty(),
            "deprecate() needs a message telling the user what to use instead",
            source_location_of(mem));
      }
    }

    consteval std::string_view name() const
    {
      return {identifier_of(member)};
    }
    consteval std::string_view display_name() const
    {
      return display_name_of(member);
    }
    consteval decltype(auto) help() const
    {
      return annotation.help;
    }
    consteval bool is_deprecated() const
    {
      return annotation.is_deprecated();
    }
    consteval std::string_view deprecation_message() const
    {
      return annotation.deprecation_message();
    }
    consteval std::meta::info type() const
    {
      return type_of(member);
    }
    consteval std::source_location source_location() const
    {
      return source_location_of(member);
    }

    static consteval auto from_info_range(std::span<std::meta::info const> infos)
    {
      return infos | std::views::transform([](auto mem) { return Self{mem}; });
    }

    consteval bool operator==(std::meta::info const& mem) const
    {
      return member == mem;
    }

    consteval bool operator==(base_info const& other) const
    {
      return member == other.member;
    }
  };

  struct option_info : base_info<option_info, option>
  {
    struct _switches
    {
      constant_string s;
      constant_string l;
    } switches;

    consteval option_info(std::meta::info mem)
        : base_info{mem},
          switches{std::make_from_tuple<_switches>(split_switches(annotation.switches))}
    {}

    consteval bool is_counter() const
    {
      return annotation.is_counter;
    }

    consteval bool is_flag() const
    {
      return annotation.is_flag;
    }

    consteval std::string_view default_text() const
    {
      return annotation.shown_default ? *annotation.shown_default : std::string_view{};
    }

    consteval char separator() const
    {
      return annotation.separator;
    }
  };

  /** @brief whether @p o is to be dispatched as the built-in @p builtin
   *
   * Either the built-in itself, or the user-declared option whose long switch
   * claims it: raw_parse leaves a claimed built-in out of the list, so the
   * handling follows the switch, not the spelling's owner.
   */
  consteval bool
      plays_role(const option_info& o, std::string_view long_switch, std::meta::info builtin)
  {
    return o.member == builtin or *o.switches.l == long_switch;
  }

  /** @brief the value a command declares as its version, or empty
   *
   * A command opts into `--version` by declaring a static member:
   * `static constexpr std::string_view version = "1.2.3";`. Without one there
   * is no value to print, so the built-in stays unregistered entirely.
   */
  template <std::meta::info I> consteval std::string_view command_version_of()
  {
    std::string_view found{};
    template for(constexpr auto mem :
                 define_static_array(meta::members_of_r(I, meta::access_context::unchecked())))
    {
      if constexpr(
          is_variable(mem)
          and is_static_member(mem)
          and has_identifier(mem)
          and identifier_of(mem)
          == "version")
      {
        const_assert(
            is_accessible(mem, meta::access_context::current()),
            "a version must be readable from outside its command, make it public",
            source_location_of(mem));
        // Read through a splice, not extract: a string_view constant is not a
        // structural type, so there is nothing for extract to pull out.
        constexpr auto version_type = decay(type_of(mem));
        if constexpr(is_convertible_type(version_type, ^^std::string_view))
        {
          found = std::string_view{[:mem:]};
        }
        else
        {
          const_assert(
              false, "a version must be convertible to std::string_view", source_location_of(mem));
        }
      }
    }
    return found;
  }

  struct argument_info : base_info<argument_info, argument>
  {
    consteval argument_info(std::meta::info mem) : base_info{mem}
    {}
  };

  struct command_info : base_info<command_info, command>
  {
    consteval command_info(std::meta::info mem) : base_info{mem}
    {}
  };

  struct env_info : base_info<env_info, env>
  {
    consteval env_info(std::meta::info mem) : base_info{mem}
    {}

    consteval std::string_view display_name() const
    {
      if(not annotation.variable->empty())
      {
        return *annotation.variable;
      }
      const auto name = without_keyword_prefix(identifier_of(member));
      refuse_empty_keyword_name(name, source_location());
      return constant_string{caseconv::to_upper_snake_case(name)};
    }

    consteval std::string_view default_text() const
    {
      return annotation.shown_default ? *annotation.shown_default : std::string_view{};
    }
  };

  /** @brief why @p e is deprecated, empty when it is not
   *
   * A member spelled both as an option and as an environment variable is one
   * item with two spellings, so deprecating either deprecates both. Where both
   * spellings carry advice of their own, the variable's own words answer.
   */
  consteval std::string_view env_deprecation_of(const env_info& e, const option_info& o)
  {
    if(e.is_deprecated())
    {
      return e.deprecation_message();
    }
    return o.is_deprecated() ? o.deprecation_message() : std::string_view{};
  }

  struct alias_ref
  {
    std::meta::info member       = meta::null;
    std::meta::info annotation   = meta::null;
    std::size_t     option_index = 0;
    constant_string s;
    constant_string l;
    constant_string help;
    constant_string shown_value;
    constant_string deprecation = "";

    consteval std::meta::info annotation_type() const
    {
      return decay(type_of(annotation));
    }
  };

  /** @brief why @p a is deprecated, empty when it is not
   *
   * An alias is a spelling of its option, so an option marked deprecated marks
   * every alias under it. An alias retired on its own — one switch going away
   * while its option and its siblings stay — answers with its own advice, which
   * is the only reason an alias carries the mark at all.
   */
  consteval std::string_view alias_deprecation_of(const alias_ref& a, const option_info& o)
  {
    if(not a.deprecation->empty())
    {
      return *a.deprecation;
    }
    return o.deprecation_message();
  }

  template <std::meta::info Ann> consteval auto alias_value_of()
  {
    constexpr auto t = decay(type_of(Ann));
    using A          = [:t:];
    return extract<A const&>(Ann).value;
  }

  /** @brief refuse @p subject of command @p command, pointing at @p loc
   *
   * The messages are assembled rather than formatted because std::format is not
   * available in a constant expression under libstdc++.
   */
  consteval void refuse_command(
      std::string_view     command,
      std::string_view     subject,
      std::string_view     reason,
      std::source_location loc)
  {
    std::string message{command};
    message += ": ";
    message += subject;
    message += ' ';
    message += reason;
    const_assert(false, message, loc);
  }

  /** @brief refuse @p mem a command line name that @p seen already hands out
   *
   * Whatever the command line looks up by name reaches the first member carrying
   * it, so two members sharing one name leave the later one unreachable. The C++
   * spelling keeps the two declarations apart, which is what makes the collision
   * hard to see: `sync` and `_cli_sync` are two members naming one command, and
   * the mark is there because the word is reserved, not because the author meant
   * two commands.
   *
   * @p kind names what is colliding, and @p name_of is how that kind of member
   * spells the name the command line sees.
   */
  template <typename NameOf>
  consteval void refuse_duplicate_name(
      std::span<std::meta::info const> seen,
      std::meta::info                  mem,
      std::string_view                 kind,
      NameOf                           name_of)
  {
    const auto name = name_of(mem);
    if(std::ranges::any_of(
           seen, [&](auto other) { return has_identifier(other) and name_of(other) == name; }))
    {
      std::string message{"two "};
      message += kind;
      message += " cannot share the name '";
      message += name;
      message += "', give one of them a name of its own";
      const_assert(false, message, source_location_of(mem));
    }
  }

  /** @brief the function a command names
   *
   * A command may be named by a function, by a variable holding something
   * callable, or by the type of one. All three reduce to a single function, and
   * everything downstream reads the parameters off that.
   */
  consteval auto command_function_of(std::meta::info R) -> std::meta::info
  {
    if(std::meta::is_function(R))
    {
      return R;
    }

    const auto call = meta::callable_function_of(R);
    if(call == meta::null)
    {
      // A generic lambda lands here: a templated call operator has no parameter
      // types until it is substituted, so there is nothing to build members
      // from.
      refuse_command(
          std::meta::identifier_of(R), "names",
          "nothing callable with parameter types a command line could fill", source_location_of(R));
    }

    // A type is named without an object, so the command has to make one.
    if(is_type(R) and not is_default_constructible_type(R))
    {
      refuse_command(
          std::meta::identifier_of(R), "names",
          "a type the command cannot build, name an object of it instead", source_location_of(R));
    }
    return call;
  }

  /** @brief one data member per parameter of @p Fn, carrying its annotations
   *
   * A command is driven off an aggregate: the parser walks the members and
   * writes parsed values into them. Describing a function's parameters as
   * members lets that same walk read a function without knowing it is one.
   *
   * Every function command goes through here, so the refusals live here too.
   */
  template <std::meta::info Command>
  consteval auto command_member_specs() -> std::vector<std::meta::info>
  {
    const auto Fn          = command_function_of(Command);
    const auto name        = std::meta::identifier_of(Command);
    const auto return_type = std::meta::return_type_of(Fn);

    if(not is_void_type(return_type) and not is_convertible_type(return_type, ^^int))
    {
      refuse_command(
          name, "returns", "something that is neither void nor convertible to int",
          source_location_of(Command));
    }

    std::vector<std::meta::info> members;
    for(auto param : std::meta::parameters_of(Fn))
    {
      const auto where = source_location_of(param);

      if(not has_identifier(param))
      {
        refuse_command(name, "an unnamed parameter", "has no member to fill", where);
        continue;
      }

      const auto param_name = std::meta::identifier_of(param);
      const auto type       = std::meta::type_of(param);

      std::string subject{"parameter '"};
      subject += param_name;
      subject += '\'';

      // data_member_spec carries no initializer, so a declared default would be
      // silently replaced by value-initialization. std::optional<T> says the
      // same thing and the parser already treats it as optional.
      if(has_default_argument(param))
      {
        refuse_command(
            name, subject,
            "has a default argument, which a command cannot carry, "
            "use std::optional<T> for an optional argument",
            where);
      }

      // A reference member makes the aggregate non default constructible, and a
      // command line has nothing to bind it to.
      if(is_reference_type(type))
      {
        refuse_command(name, subject, "is a reference, which a command cannot bind", where);
      }

      const auto annotations = annotations_of(param);

      // A sub-command is descended into and called. A function parameter is not
      // something to descend into, so both the annotated form and the implicit
      // one are refused instead of becoming an unreachable sub-command.
      bool is_sub_command =
          annotations.empty() and is_class_type(type) and meta::has_annotation(type, ^^command);
      for(auto a : annotations)
      {
        is_sub_command |= decay(type_of(constant_of(a))) == ^^command;
      }
      if(is_sub_command)
      {
        refuse_command(
            name, subject,
            "names a sub-command, which a command's parameters cannot hold, "
            "use a nested struct for a command that has sub-commands of its own",
            where);
      }

      members.push_back(
          std::meta::data_member_spec(type, {.name = param_name, .annotations = annotations}));
    }
    return members;
  }

  /** @brief the command annotation carried by @p Fn, or a default one */
  consteval auto command_annotation_of(std::meta::info Fn) -> command
  {
    try
    {
      return meta::annotation_value_of_with<command>(Fn);
    }
    catch(std::meta::exception const&)
    {
      return {};
    }
  }

  /** @brief holder for the aggregate a function command is parsed into
   *
   * define_aggregate has to be evaluated from a consteval block with no scope
   * between the block and the type it completes, which rules out completing a
   * namespace-scope type from inside a function. A member class of the same
   * class template as the block satisfies it, and gives the aggregate a name
   * that varies with Fn. That last part is load bearing: reflections of the
   * members of two same-named local classes are interchanged by
   * define_static_array under GCC 16, so a local aggregate would let two
   * commands declaring the same parameters read each other's members.
   */
  template <std::meta::info Fn> struct command_of
  {
    static constexpr auto function = Fn;

    struct args;
    consteval
    {
      std::meta::define_aggregate(^^args, command_member_specs<Fn>());
    }
  };

  /** @brief the aggregate @p Fn is parsed into, one member per parameter */
  template <std::meta::info Fn> using command_args = typename command_of<Fn>::args;

  /** @brief the command annotation describing @p I
   *
   * A synthesized aggregate never carries one of its own: an annotation written
   * on a declaration completed by define_aggregate is dropped, under GCC 16,
   * whenever the declaration sits in a template. The holder that declared it
   * names the function, and the function is what the user annotated.
   */
  consteval auto command_annotation_for(std::meta::info I) -> command
  {
    const auto holder = parent_of(dealias(I));
    if(is_type(holder) and has_template_arguments(holder) and template_of(holder) == ^^command_of)
    {
      return command_annotation_of(extract<std::meta::info>(template_arguments_of(holder)[0]));
    }
    return command_annotation_of(I);
  }

  template <std::meta::info Mem> consteval void collect_aliases(std::vector<alias_ref>& aliases)
  {
    if constexpr(
        is_nonstatic_data_member(Mem) and is_accessible(Mem, meta::access_context::current()))
    {
      template for(constexpr auto a : define_static_array(annotations_of(Mem)))
      {
        constexpr auto ai = constant_of(a);
        constexpr auto at = decay(type_of(ai));
        if constexpr(meta::is_template_instance_of(at, ^^alias))
        {
          using A     = [:at:];
          A const& al = extract<A const&>(ai);
          const_assert(
              meta::has_annotation(Mem, ^^option),
              "an alias belongs on a cli::option, give this member an option",
              source_location_of(Mem));
          using V = std::remove_cvref_t<decltype(al.value)>;
          const_assert(
              enum_c<V> or std::same_as<V, bool> or std::integral<V> or std::floating_point<V>,
              "an alias value must be an enumerator, bool, integer, or floating-point value",
              source_location_of(Mem));
          const_assert(
              is_convertible_type(template_arguments_of(at)[0], type_of(Mem)),
              "an alias value must convert to its option's member type", source_location_of(Mem));

          if constexpr(meta::has_annotation(Mem, ^^option))
          {
            constexpr option_info o{Mem};
            constexpr bool        toggles = o.is_flag() and not o.is_counter();
            if constexpr(toggles)
            {
              constexpr std::string_view msg =
                  "a flag's alias is a toggle that sets the flag, so it carries no value — "
                  "spell it with the switches and the help only";
              if constexpr(std::same_as<V, bool>)
              {
                const_assert(al.value, msg, source_location_of(Mem));
              }
              else
              {
                const_assert(false, msg, source_location_of(Mem));
              }
            }
            else if constexpr(std::same_as<V, bool> and type_of(Mem) != ^^bool)
            {
              const_assert(
                  false,
                  "a bool alias belongs to a flag option — this member is not a bool, give the "
                  "alias its value",
                  source_location_of(Mem));
            }
          }
          constexpr auto             swt = split_switches(*al.switches);
          constexpr std::string_view s   = std::get<0>(swt);
          constexpr std::string_view l   = std::get<1>(swt);
          const_assert(
              not(s.empty() and l.empty()),
              "an alias needs a switch to be typed, spell it: \"-x\", \"--ex\" or \"-x,--ex\"",
              source_location_of(Mem));
          for(std::string_view sw : {s, l})
          {
            if(not sw.empty() and not sw.starts_with('-'))
            {
              std::string message{"the alias switch '"};
              message += sw;
              message += "' can never be typed, a switch starts with '-'";
              const_assert(false, message, source_location_of(Mem));
            }
          }
          aliases.push_back(
              alias_ref{
                  .member       = Mem,
                  .annotation   = ai,
                  .option_index = 0,
                  .s            = constant_string{s},
                  .l            = constant_string{l},
                  .help         = al.help,
                  .shown_value  = constant_string{value_text(al.value)},
                  .deprecation  = constant_string{al.deprecation_message()},
              });
        }
      }
    }
  }

  template <std::meta::info I, bool include_install_completion = true> constexpr auto raw_parse()
  {
    std::vector<std::meta::info> arguments;
    std::vector<std::meta::info> options;
    std::vector<std::meta::info> sub_commands;
    std::vector<std::meta::info> env_vars;
    std::vector<alias_ref>       aliases;

    // Where the built-in --version line belongs: the declaration point of the
    // static member carrying the version. Unset until such a member shows up.
    std::size_t version_position = std::string_view::npos;

    std::vector<constant_string> sections{constant_string{std::string_view{}}};
    std::vector<std::size_t>     option_sections;
    std::size_t                  current_section = 0;

    // The section the inserted --version takes when it splices in at the
    // static version member's declaration point.
    std::size_t version_section = 0;

    // Walked with an unchecked context and filtered by hand rather than asking
    // for accessible members only: a sub-command that cannot be reached needs
    // to be refused by name, and a member the walk never returns cannot be.
    // Data members keep exactly the visibility they had, which is public.
    //
    // Recursive through bases, so a command can inherit its options from a
    // shared struct. The case that needs it is a command with sub-commands:
    // an option on the parent has to be typed before the verb, which nobody
    // does, so the options belong on every sub-command, and writing them out
    // once per sub-command is how they drift apart. Base members come first,
    // which puts inherited options above own ones in the help text.
    template for(constexpr auto mem :
                 define_static_array(meta::members_of_r(I, meta::access_context::unchecked())))
    {
      if constexpr(is_function(mem))
      {
        // A member function is a sub-command only when it says so. Everything
        // else a class declares, operator() included, is left alone.
        if(meta::has_annotation(mem, ^^command))
        {
          const_assert(
              is_accessible(mem, meta::access_context::current()),
              "a sub-command must be reachable from outside its command, make it public",
              source_location_of(mem));
          // Two overloads share one identifier, and a marked name shares it with
          // the plain spelling of the same word, so only the first would ever be
          // reachable and the rest would be dead.
          refuse_duplicate_name(
              sub_commands, mem, "sub-commands", [](auto m) { return display_name_of(m); });
          sub_commands.push_back(mem);
        }
        continue;
      }
      // A nested type carrying the annotation is reached through the member
      // that holds it, so only the member counts. Anything else that is not a
      // data member has no value to parse into. A member function template is
      // among them, and cannot even be asked: annotations_of accepts a
      // function but not a function template, and throws on one.
      if constexpr(not is_nonstatic_data_member(mem))
      {
        if constexpr(is_variable(mem) and is_static_member(mem))
        {
          if constexpr(has_identifier(mem) and identifier_of(mem) == "version")
          {
            version_position = options.size();
            version_section  = current_section;
          }
          else if constexpr(decay(type_of(mem)) == ^^section)
          {
            constexpr section marker = [:mem:];
            sections.push_back(marker.title);
            current_section = sections.size() - 1;
          }
        }
        continue;
      }
      if constexpr(not is_accessible(mem, meta::access_context::current()))
      {
        continue;
      }
      if constexpr(is_nonstatic_data_member(mem) and decay(type_of(mem)) == ^^section)
      {
        const_assert(
            false, "a section marker must be a static constexpr cli::section member",
            source_location_of(mem));
      }
      auto annotations = annotations_of(mem);
      if(annotations.empty())
      {
        // check if member is a sub-command
        auto type = type_of(mem);
        if(is_class_type(type) and meta::has_annotation(type, ^^command))
        {
          // Distinct identifiers, one command: `sync` beside `_cli_sync` would
          // leave the second never typed.
          refuse_duplicate_name(
              sub_commands, mem, "sub-commands", [](auto m) { return display_name_of(m); });
          sub_commands.push_back(mem);
        }
        else
        {
          continue;
        }
      }
      else
      {
        for(auto a : annotations)
        {
          auto AT = decay(type_of(constant_of(a)));
          if(AT == ^^argument)
          {
            // Arguments are filled by position, so a shared name costs nothing
            // at the parse. It still prints twice in help and names nothing in a
            // missing-argument message, which is what the reader has to go on.
            refuse_duplicate_name(
                arguments, mem, "arguments", [](auto m) { return display_name_of(m); });
            arguments.push_back(mem);
          }
          else if(AT == ^^option)
          {
            const auto opt = option_info{mem};
            // A switch is how an option is spelled on the command line. An
            // empty one names nothing, and one without the dash that routes a
            // token to option lookup can never be typed — both leave a dead
            // option, so they are refused rather than carried.
            if(opt.switches.s->empty() and opt.switches.l->empty())
            {
              const_assert(
                  false,
                  "an option needs a switch to be typed, spell it: \"-x\", \"--ex\" or \"-x,--ex\"",
                  source_location_of(mem));
            }
            for(std::string_view sw : {*opt.switches.s, *opt.switches.l})
            {
              if(not sw.empty() and not sw.starts_with('-'))
              {
                std::string message{"the switch '"};
                message += sw;
                message += "' can never be typed, a switch starts with '-'";
                const_assert(false, message, source_location_of(mem));
              }
            }
            // A switch may only be claimed once: two options spelling the same
            // switch would make the second one unreachable.
            std::string_view dup{};
            for(auto other : options)
            {
              const auto o = option_info{other};
              if((not opt.switches.s->empty() and *opt.switches.s == *o.switches.s)
                 or (not opt.switches.l->empty() and *opt.switches.l == *o.switches.l))
              {
                dup = not opt.switches.s->empty() and *opt.switches.s == *o.switches.s
                        ? *opt.switches.s
                        : *opt.switches.l;
                break;
              }
            }
            if(not dup.empty())
            {
              std::string message{"two options cannot share the flag '"};
              message += dup;
              message += "', give one of them a flag of its own";
              const_assert(false, message, source_location_of(mem));
            }
            options.push_back(mem);
            option_sections.push_back(current_section);
          }
          else if(AT == ^^command)
          {
            refuse_duplicate_name(
                sub_commands, mem, "sub-commands", [](auto m) { return display_name_of(m); });
            sub_commands.push_back(mem);
          }
          else if(AT == ^^env)
          {
            // Two members reading one variable is one variable, and the help
            // listing offers the reader no way to tell them apart.
            refuse_duplicate_name(env_vars, mem, "environment variables", [](auto m) {
              return env_info{m}.display_name();
            });

            if(meta::has_annotation(mem, ^^option))
            {
              const env_info door{mem};
              const_assert(
                  (*door.help()).empty() and door.annotation.shown_default == nullptr,
                  "an option's environment door is listed from the option, give it no help or "
                  "default of its own",
                  source_location_of(mem));
            }
            env_vars.push_back(mem);
          }
        }
        collect_aliases<mem>(aliases);
      }
    }

    std::vector<std::string_view> declared;
    for(auto mem : options)
    {
      const auto sw = option_info{mem}.switches;
      if(not sw.l->empty())
      {
        declared.push_back(*sw.l);
      }
    }
    const auto declared_as = [&](std::string_view sw) {
      return std::ranges::find(declared, sw) != declared.end();
    };
    // Appended built-ins join the section the walk ended in — the last one
    // declared — so an appended --help prints at the end of the listing.
    if(not declared_as("--help"))
    {
      options.push_back(^^help_option);
      option_sections.push_back(current_section);
    }
    if(not command_version_of<I>().empty() and not declared_as("--version"))
    {
      const auto pos = static_cast<std::ptrdiff_t>(version_position);
      options.insert(options.begin() + pos, ^^version_option);
      option_sections.insert(option_sections.begin() + pos, version_section);
    }
    if constexpr(include_install_completion)
    {
      if(not declared_as("--install-completion"))
      {
        options.push_back(^^install_completion_option);
        option_sections.push_back(current_section);
      }
      if(not declared_as("--show-completion"))
      {
        options.push_back(^^show_completion_option);
        option_sections.push_back(current_section);
      }
    }

    for(auto& al : aliases)
    {
      bool have = false;
      for(std::size_t i = 0; i < options.size(); ++i)
      {
        if(option_info{options[i]}.member == al.member)
        {
          al.option_index = i;
          have            = true;
          break;
        }
      }
      const_assert(
          have, "an alias belongs on a cli::option, give this member an option",
          source_location_of(al.member));
    }
    for(std::size_t x = 0; x < aliases.size(); ++x)
    {
      const alias_ref& al = aliases[x];
      for(std::string_view sw : {std::string_view{*al.s}, std::string_view{*al.l}})
      {
        if(sw.empty())
        {
          continue;
        }
        for(auto m : options)
        {
          const auto o = option_info{m};
          if((not o.switches.s->empty() and sw == *o.switches.s)
             or (not o.switches.l->empty() and sw == *o.switches.l))
          {
            std::string message{"the alias switch '"};
            message += sw;
            message += "' is already used, give the alias a switch no option or alias takes";
            const_assert(false, message, source_location_of(al.member));
          }
        }
        for(std::size_t y = 0; y < x; ++y)
        {
          const alias_ref& other = aliases[y];
          if(sw == *other.s or sw == *other.l)
          {
            std::string message{"two aliases cannot share the switch '"};
            message += sw;
            message += "', give each a switch of its own";
            const_assert(false, message, source_location_of(al.member));
          }
        }
      }
    }

    std::vector<std::meta::info> display_env = env_vars;
    template for(constexpr auto mem :
                 define_static_array(meta::members_of_r(I, meta::access_context::unchecked())))
    {
      if constexpr(
          is_variable(mem) and is_static_member(mem) and meta::has_annotation(mem, ^^document_env))
      {
        constexpr auto named = meta::annotation_value_of_with<document_env>(mem).envs;
        if constexpr(named != meta::null)
        {
          template for(constexpr auto dm : define_static_array(
                           meta::members_of_r(named, meta::access_context::unchecked())))
          {
            if constexpr(is_nonstatic_data_member(dm) and meta::has_annotation(dm, ^^env))
            {
              if(std::ranges::find(display_env, dm) == display_env.end())
              {
                display_env.push_back(dm);
              }
            }
          }
        }
      }
    }

    return std::tuple{define_static_array(arguments),    define_static_array(options),
                      define_static_array(sub_commands), define_static_array(env_vars),
                      define_static_array(sections),     define_static_array(option_sections),
                      define_static_array(aliases),      define_static_array(display_env)};
  }

  template <std::meta::info I, bool include_install_completion = true> constexpr auto parse()
  {
    static constexpr auto raw    = raw_parse<I, include_install_completion>();
    static constexpr auto args   = argument_info::from_info_range(std::get<0>(raw));
    static constexpr auto opts   = option_info::from_info_range(std::get<1>(raw));
    static constexpr auto s_cmds = command_info::from_info_range(std::get<2>(raw));
    // static constexpr auto envs   = env_info::from_info_range(std::get<3>(raw));
    // runtime reads from 3
    static constexpr auto envs = env_info::from_info_range(std::get<7>(raw));
    return std::tuple{args, opts, s_cmds, envs};
  }

  /** @brief fold @p text into lines no wider than @p width columns
   *
   * Lines are joined with @p break_to, which carries the indent that lands a
   * continuation under the text above it. A word too long for the width is
   * written whole rather than cut: a help sentence is folded, never truncated.
   * A width of zero asks for no folding at all.
   */
  inline std::string wrapped(std::string_view text, std::size_t width, std::string_view break_to)
  {
    std::string out;
    std::size_t used = 0;

    for(auto at = text.find_first_not_of(' '); at != std::string_view::npos;)
    {
      auto end  = text.find(' ', at);
      auto stop = end == std::string_view::npos ? text.size() : end;
      auto size = stop - at;

      if(used != 0 and width != 0 and used + 1 + size > width)
      {
        out += break_to;
        used = 0;
      }
      if(used != 0)
      {
        out += ' ';
        ++used;
      }
      out += text.substr(at, size);
      used += size;

      at = text.find_first_not_of(' ', stop);
    }

    return out;
  }

  inline std::string
      deprecation_note(std::string_view help, bool deprecated, std::string_view message)
  {
    if(not deprecated)
    {
      return std::string{help};
    }
    return "[deprecated: " + std::string{message} + "] " + std::string{help};
  }

  inline void deprecation_warning(std::string_view spelling, std::string_view message)
  {
    std::println(std::cerr, "warning: '{}' is deprecated: {}", spelling, message);
  }

  template <
      std::meta::info I,
      bool            include_install_completion = true,
      std::size_t     max_width                  = default_max_width>
  void usage_of(std::string_view program)
  {
    static constexpr auto description                = command_annotation_for(I);
    static constexpr auto [args, opts, s_cmds, envs] = parse<I, include_install_completion>();
    // The option rows pair with section ids by position, so that walk goes
    // over the raw members; parse() hands out views, which cannot index.
    static constexpr auto        raw             = raw_parse<I, include_install_completion>();
    static constexpr auto        option_infos    = std::get<1>(raw);
    static constexpr auto        sections        = std::get<4>(raw);
    static constexpr auto        option_sections = std::get<5>(raw);
    static constexpr auto        aliases         = std::get<6>(raw);
    static constexpr std::size_t min_id_size     = 16;

    if(auto pos = program.find_last_of("/\\"); pos != std::string_view::npos)
    {
      program.remove_prefix(pos + 1);
    }

    std::string usage_msg = std::format("USAGE: {} ", program);
    if constexpr(not args.empty())
    {
      usage_msg += "<ARGUMENTS...> ";
    }
    if constexpr(not s_cmds.empty())
    {
      usage_msg += "<COMMAND> ";
    }
    if constexpr(not opts.empty())
    {
      usage_msg += "[OPTIONS...]";
    }

    std::println("{}", usage_msg);

    if constexpr(constexpr auto help = description.help; not help->empty())
    {
      std::println();
      std::println("{}", wrapped(*help, max_width, "\n"));
      std::println();
    }

    std::size_t help_id_size = min_id_size;
    template for(constexpr auto a : args)
    {
      help_id_size = std::max(help_id_size, a.display_name().size());
    }
    template for(constexpr auto opt : opts)
    {
      constexpr auto sz = [&]() consteval {
        if(opt.switches.s->empty())
        {
          return opt.switches.l->size();
        }
        if(opt.switches.l->empty())
        {
          return opt.switches.s->size();
        }
        return opt.switches.s->size() + opt.switches.l->size() + 2;
      }();
      help_id_size = std::max(help_id_size, sz);
    }
    template for(constexpr auto a : aliases)
    {
      constexpr auto sz = [&]() consteval {
        if(a.s->empty())
        {
          return a.l->size();
        }
        if(a.l->empty())
        {
          return a.s->size();
        }
        return a.s->size() + a.l->size() + 2;
      }();
      help_id_size = std::max(help_id_size, sz);
    }
    template for(constexpr auto e : envs)
    {
      help_id_size = std::max(help_id_size, e.display_name().size());
    }
    template for(constexpr auto c : s_cmds)
    {
      help_id_size = std::max(help_id_size, c.display_name().size());
    }

    // minimum of 5
    help_id_size += 4;

    // A row is the indent, the id padded to help_id_size, and a space, so its
    // help begins three columns along. It folds into the rest of the terminal —
    // a name column wider than the terminal leaves the help unfolded rather
    // than one word per line.
    const std::size_t help_indent = 3 + help_id_size;
    const std::size_t help_width  = max_width > help_indent ? max_width - help_indent : 0;
    const std::string help_break  = "\n" + std::string(help_indent, ' ');

    if constexpr(not args.empty())
    {
      std::println("ARGUMENTS:");
      template for(constexpr auto a : args)
      {
        std::println(
            "  {:{}} {}", a.display_name(), help_id_size,
            wrapped(*a.help(), help_width, help_break));
      }

      std::println();
    }

    if constexpr(not s_cmds.empty())
    {
      std::println("COMMANDS:");
      template for(constexpr auto c : s_cmds)
      {
        std::println(
            "  {:{}} {}", c.display_name(), help_id_size,
            wrapped(
                deprecation_note(*c.help(), c.is_deprecated(), c.deprecation_message()), help_width,
                help_break));
      }
      std::println();
    }

    {
      std::println("OPTIONS:");

      // A section titles once, at its first row, and the implicit first
      // section carries an empty title — so a command without markers prints
      // exactly what it printed before.
      template for(constexpr auto ii : std::views::iota(std::size_t(0), option_infos.size()))
      {
        constexpr auto opt  = option_info{option_infos[ii]};
        constexpr auto sidx = option_sections[ii];
        // option_sections is non-decreasing by construction: it follows the
        // walk, and every insertion takes the section of its position.
        constexpr auto prev = ii == 0 ? std::size_t{0} : option_sections[ii - 1];
        if constexpr(sidx != prev and not sections[sidx]->empty())
        {
          std::println("\n{}", *sections[sidx]);
        }

        constexpr auto [s, l] = opt.switches;
        auto switches_str     = [&]() {
          if(s->empty())
          {
            return std::string{*l};
          }
          if(l->empty())
          {
            return std::string{*s};
          }
          return std::format("{}, {}", *s, *l);
        }();

        auto help_text =
            deprecation_note(*opt.help(), opt.is_deprecated(), opt.deprecation_message());
        constexpr auto stated = opt.default_text();
        if(not stated.empty())
        {
          help_text += " (default: " + std::string{stated} + ")";
        }
        if constexpr(meta::has_annotation(opt.member, ^^env))
        {
          constexpr std::string_view env_name = env_info{opt.member}.display_name();
          help_text += " [env: " + std::string{env_name} + "]";
        }
        std::println(
            "  {:{}} {}", switches_str, help_id_size, wrapped(help_text, help_width, help_break));

        template for(constexpr auto a : aliases)
        {
          if constexpr(a.member == opt.member)
          {
            constexpr std::string_view parent =
                l->empty() ? std::string_view{*s} : std::string_view{*l};
            constexpr std::string_view as = *a.s;
            constexpr std::string_view al = *a.l;
            constexpr std::string_view ah = *a.help;
            constexpr std::string_view av = *a.shown_value;
            std::string alias_switches    = as.empty() ? std::string{al}
                                          : al.empty() ? std::string{as}
                                                       : std::string{as} + ", " + std::string{al};

            constexpr bool             toggle      = opt.is_flag() and not opt.is_counter();
            constexpr std::string_view deprecation = alias_deprecation_of(a, opt);
            std::string alias_help = deprecation_note(ah, not deprecation.empty(), deprecation)
                                   + " (alias: "
                                   + std::string{parent}
                                   + (toggle ? std::string{} : " " + std::string{av})
                                   + ")";
            std::println(
                "  {:{}} {}", alias_switches, help_id_size,
                wrapped(alias_help, help_width, help_break));
          }
        }
      }

      std::println();
    }

    if constexpr(not envs.empty())
    {
      std::println("ENVIRONMENT VARIABLES");
      template for(constexpr auto e : envs)
      {
        constexpr bool dual = meta::has_annotation(e.member, ^^option);
        constexpr auto sentence =
            dual ? std::string_view{*option_info{e.member}.help()} : std::string_view{*e.help()};
        constexpr auto stated = dual ? option_info{e.member}.default_text() : e.default_text();
        constexpr auto deprecation =
            dual ? env_deprecation_of(e, option_info{e.member}) : e.deprecation_message();
        auto env_help = deprecation_note(sentence, not deprecation.empty(), deprecation);
        if(not stated.empty())
        {
          env_help += " (default: " + std::string{stated} + ")";
        }
        std::println(
            "  {:{}} {}", e.display_name(), help_id_size,
            wrapped(env_help, help_width, help_break)); // FIXME caseconv::
      }
    }

    std::println();
  }

  inline void version_of(std::string_view program, std::string_view version)
  {
    if(auto pos = program.find_last_of("/\\"); pos != std::string_view::npos)
    {
      program.remove_prefix(pos + 1);
    }
    std::println("{} {}", program, version);
  }

  /** @brief the validator @p mem declares, or @c meta::null
   *
   * An explicit `[[= validate{...}]]` on the member names it. Without one the
   * member's type may carry its own, which reaches every member of that type —
   * a completer riding on its own value is the same trick.
   */
  consteval std::meta::info validator_of(std::meta::info mem)
  {
    if(meta::has_annotation(mem, ^^validate))
    {
      return meta::annotation_value_of_with<validate>(mem).validator;
    }
    const auto type = remove_cvref(type_of(mem));
    if(is_class_type(type) and meta::has_annotation(type, ^^validate))
    {
      return meta::annotation_value_of_with<validate>(type).validator;
    }
    return meta::null;
  }

  consteval std::meta::info command_validator_of(std::meta::info cls)
  {
    constexpr auto ctx = meta::access_context::current();
    if(meta::has_annotation(cls, ^^validate))
    {
      return meta::annotation_value_of_with<validate>(cls).validator;
    }
    for(const auto base : bases_of(cls, ctx))
    {
      if(auto v = command_validator_of(type_of(base)); v != meta::null)
      {
        return v;
      }
    }
    return meta::null;
  }

  constexpr auto check_failure =
      []<typename Text>(Text const& text) -> std::expected<void, std::string> {
    std::string message{text};
    if(message.empty())
    {
      message = "failed validation";
    }
    return std::unexpected(std::move(message));
  };

  constexpr auto wrap_check_result =
      []<typename R>(R const& result) -> std::expected<void, std::string> {
    if constexpr(requires {
                   result.has_value();
                   result.error();
                 })
    {
      if(result.has_value())
      {
        return {};
      }
      return check_failure(result.error());
    }
    else if constexpr(requires {
                        result.has_value();
                        result.value();
                      })
    {
      if(not result.has_value())
      {
        return {};
      }
      return check_failure(result.value());
    }
    else if constexpr(requires {
                        static_cast<bool>(result);
                        result.error();
                      })
    {
      if(static_cast<bool>(result))
      {
        return {};
      }
      return check_failure(result.error());
    }
    else if constexpr(requires { static_cast<bool>(result); })
    {
      if(static_cast<bool>(result))
      {
        return {};
      }
      return std::unexpected(std::string{"failed validation"});
    }
    else
    {
      static_assert(
          false, "a check must return bool, an optional (an engaged optional is the error and "
                 "carries the text), or something with has_value() and error() like std::expected");
    }
  };

  template <std::meta::info Validator> struct value_validator
  {
    template <typename T, typename Cli>
    static std::expected<void, std::string> check(T const& value, Cli&& cli)
    {
      if constexpr(requires { [:Validator:](value); })
      {
        return wrap_check_result([:Validator:](value));
      }
      else if constexpr(requires { [:Validator:](cli, value); })
      {
        return wrap_check_result([:Validator:](cli, value));
      }
      else if constexpr(requires { cli.[:Validator:](value); })
      {
        return wrap_check_result(cli.[:Validator:](value));
      }
      else
      {
        static_assert(false, "a validator must be callable with (value) or (cli, value)");
      }
    }
  };

  /** @brief run the whole-command check @p Validator against the finished command
   *
   * Called with the command, or as a member of the command — the validator
   * forms minus the value, which is no longer one member's. Every member
   * holds the value parsing left it, environment values applied, so the
   * check reads options in any order and flags alike.
   */
  template <std::meta::info Validator> struct command_validator
  {
    template <typename Cli> static std::expected<void, std::string> check(Cli&& cli)
    {
      if constexpr(requires { [:Validator:](cli); })
      {
        return wrap_check_result([:Validator:](cli));
      }
      else if constexpr(requires { cli.[:Validator:](); })
      {
        return wrap_check_result(cli.[:Validator:]());
      }
      else
      {
        static_assert(false, "a command check must be callable with the command, or be a member");
      }
    }
  };

  enum class parsing_state
  {
    completed,
    completion_check,
    command_check,
    invalid_argument_value,
    invalid_env_value,
    invalid_option_value,
    missing_option,
    missing_option_value,
    option_value_check,
    missing_argument,
    missing_command,
    unknown_option,
    unexpected_argument,
    mutually_exclusive,
  };

  template <constant items> struct item_tracker
  {
    static constexpr auto           N = items->size();
    std::array<bool, N>             _used{};
    std::array<std::string_view, N> _spell{}; // the switch text that first used each item

    using value_type = typename decltype(items)::type::value_type;

    constexpr void mark_used(std::size_t idx, std::string_view spelling = {})
    {
      _used[idx]  = true;
      _spell[idx] = spelling;
    }

    template <value_type value> constexpr void mark_used(std::string_view spelling = {})
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if constexpr(value == items->at(ii))
        {
          _used[ii]  = true;
          _spell[ii] = spelling;
          return;
        }
      }
    }

    constexpr std::string_view spelling(std::size_t idx) const
    {
      return _spell[idx];
    }

    template <value_type value> constexpr std::string_view spelling() const
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if constexpr(value == items->at(ii))
        {
          return _spell[ii];
        }
      }
      std::unreachable();
    }

    constexpr bool is_used(std::size_t idx) const
    {
      return _used[idx];
    }

    template <value_type value> constexpr bool is_used()
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if constexpr(value == items->at(ii))
        {
          return _used[ii];
        }
      }
      std::unreachable();
    }

    static constexpr std::size_t size()
    {
      return N;
    }

    constexpr bool all_used() const
    {
      return std::ranges::all_of(_used, std::identity{});
    }

    auto unused([[maybe_unused]] auto fn) const
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if(not _used[ii])
        {
          fn.template operator()<items->at(ii)>();
        }
      }
    }

    auto first_unused([[maybe_unused]] auto fn) const
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if(not _used[ii])
        {
          fn.template operator()<items->at(ii)>();
          return;
        }
      }
    }

    auto last_used([[maybe_unused]] auto fn) const
    {
      // FIXME: this double loop is a workaround due to GCC bug...
      [[maybe_unused]] std::size_t last_used_idx = std::numeric_limits<std::size_t>::max();
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if(_used[ii])
        {
          last_used_idx = ii;
        }
      }
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if(ii == last_used_idx)
        {
          fn.template operator()<items->at(ii)>();
          return;
        }
      }
    }

    auto used([[maybe_unused]] auto fn) const
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        if(_used[ii])
        {
          fn(items.view()[ii]);
        }
      }
    }

    constexpr auto all([[maybe_unused]] auto fn) const
    {
      template for(constexpr auto ii : std::views::iota(0uz, N))
      {
        fn.template operator()<items->at(ii)>();
      }
    }
  };

  template <constant items> constexpr auto make_tracker()
  {
    return item_tracker<items>{};
  }

  /** @brief how a parsed command is run
   *
   * A hand written command carries its state in its members and is called with
   * nothing. A synthesized one carries a function's arguments instead and has
   * no call operator at all, so what it means to call it is supplied alongside
   * it rather than found on it.
   *
   * The constraint is what keeps a command holding nothing but sub-commands
   * reporting missing_command at run time instead of failing to compile.
   */
  inline constexpr auto default_invoker = []<typename C>(C& cli) -> decltype(auto)
    requires requires { cli(); }
  { return cli(); };

  template <
      typename Cmd,
      bool        include_install_completion = true,
      std::size_t max_width                  = default_max_width,
      typename Invoker                       = decltype(default_invoker)>
  struct parse_trackers
  {
    static constexpr auto cmd_type = remove_cvref(^^Cmd);

    static constexpr auto _raw = raw_parse<cmd_type, include_install_completion>();

    static constexpr constant<std::vector<argument_info>> args =
        argument_info::from_info_range(std::get<0>(_raw)) | std::ranges::to<std::vector>();
    static constexpr constant<std::vector<option_info>> opts =
        option_info::from_info_range(std::get<1>(_raw)) | std::ranges::to<std::vector>();
    static constexpr constant<std::vector<command_info>> cmds =
        command_info::from_info_range(std::get<2>(_raw)) | std::ranges::to<std::vector>();
    static constexpr constant<std::vector<env_info>> envs =
        env_info::from_info_range(std::get<3>(_raw)) | std::ranges::to<std::vector>();
    static constexpr constant<std::vector<alias_ref>> aliases =
        std::get<6>(_raw) | std::ranges::to<std::vector>();

    Cmd& root;

    // How the command is run travels with the trackers because the state
    // handler is what runs it, and a sub-command may be reached through an
    // invoker the handler never saw. A member function sub-command is exactly
    // that case: it needs the parent bound, and the handler was built before
    // the parent existed.
    Invoker invoker;

    // A template so that an unrunnable command is a substitution failure the
    // caller can test for. A non-template member has its declaration
    // instantiated with the class, which would make it a hard error instead.
    template <typename Self = Cmd>
    constexpr auto invoke() const -> decltype(std::declval<Invoker const&>()(std::declval<Self&>()))
    {
      return invoker(root);
    }

    item_tracker<args> args_track{};
    item_tracker<opts> opts_track{};
    item_tracker<cmds> cmds_track{};

    struct _current
    {
      std::string_view view;
      std::string_view value_view;
      std::errc        parse_error = {};
      // The message a validator answered with, empty when the failure came
      // from parsing alone. A string, not a view: a validator may build it.
      std::string validation_error{};
      // The switch that first claimed the member, named alongside view when an
      // option and its aliases, or two aliases, are typed together.
      std::string_view first_switch{};

      bool is_option() const
      {
        return not view.empty() and view[0] == '-';
      }

    } current{};

    void init_current(std::string_view v)
    {
      current.view             = v;
      current.value_view       = {};
      current.parse_error      = {};
      current.validation_error = {};
      current.first_switch     = {};
    }

    std::string_view command{};
    std::string_view program{};
    parsing_state    state = parsing_state::completed;
    // Names of the positional arguments left unfilled, comma-separated, when
    // the state is missing_argument. The parser finds them after the token
    // loop, where current.view no longer names anything useful, so they are
    // carried her.
    std::string missing_arguments{};
    std::size_t index = 1;

    void usage() const
    {
      usage_of<cmd_type, include_install_completion, max_width>(command);
    }
  };

  /** @brief call the sub-command @p Fn on the command that declares it
   *
   * A member function sub-command is the one shape where the parsed arguments
   * and the object they run against live in two different places: the
   * arguments in the synthesized aggregate, the object in the parent whose own
   * options were parsed before the descent. Binding the parent here is what
   * lets the sub-command read them.
   */
  template <std::meta::info Fn> constexpr auto member_invoker(auto& parent)
  {
    return [&parent](auto& cli) -> decltype(auto) {
      return std::apply(
          [&parent](auto&&... args) -> decltype(auto) { return (parent.[:Fn:])(args...); },
          reflex::to_tuple(cli));
    };
  }

  /** @brief call what @p Command names with the arguments parsed for it
   *
   * A function and a variable holding a callable are both spliced and called,
   * which is what carries a capturing lambda's state to the call: the state is
   * in the variable the user named. A type is built first, so a function object
   * has to be default constructible to be a command.
   */
  template <std::meta::info Command>
  inline constexpr auto function_invoker = [](auto& cli) -> decltype(auto) {
    // to_tuple returns by value, so the pack binds by forwarding reference.
    return std::apply(
        [](auto&&... args) -> decltype(auto) {
          if constexpr(std::meta::is_type(Command))
          {
            return typename[:Command:]{}(args...);
          }
          else
          {
            return [:Command:](args...);
          }
        },
        reflex::to_tuple(cli));
  };

  // command line, environment, initializer
  template <typename Cli, typename Trackers, typename Handler>
  int apply_environment(Cli& cli, Trackers& trackers, Handler& state_handler)
  {
    template for(constexpr auto e : *trackers.envs)
    {
      bool             passed_on_cli = false;
      std::string_view deprecation   = e.deprecation_message();
      template for(constexpr auto o : *trackers.opts)
      {
        if constexpr(o.member == e.member)
        {
          passed_on_cli = trackers.opts_track.template is_used<o>();
          deprecation   = env_deprecation_of(e, o);
        }
      }
      if(passed_on_cli)
      {
        continue;
      }

      const std::string name{e.display_name()};
      const char*       raw = std::getenv(name.c_str());
      if(raw == nullptr or *raw == '\0')
      {
        continue;
      }

      if(not deprecation.empty())
      {
        deprecation_warning(name, deprecation);
      }

      constexpr auto type = e.type();
      using V             = [:type:];
      if constexpr(seq_c<V>)
      {
        const_assert(
            false, "an environment variable carries a single value, not a container",
            e.source_location());
      }
      else
      {
        constexpr auto validator = validator_of(e.member);
        trackers.init_current(name);
        trackers.current.value_view = std::string_view{raw};
        auto parsed                 = reflex::parse_strict<V>(trackers.current.value_view);
        if(not parsed)
        {
          trackers.current.parse_error = parsed.error();
          trackers.state               = parsing_state::invalid_env_value;
          state_handler(trackers);
          return 1;
        }
        if constexpr(validator != meta::null)
        {
          if(auto checked = value_validator<validator>::check(parsed.value(), cli); not checked)
          {
            trackers.current.validation_error = std::move(checked).error();
            trackers.state                    = parsing_state::invalid_env_value;
            state_handler(trackers);
            return 1;
          }
        }
        cli.[:e.member:] = std::move(parsed).value();
      }
    }
    return 0;
  }

  template <
      bool        show_help                  = true,
      bool        include_install_completion = true,
      std::size_t max_width                  = default_max_width,
      typename Cli,
      typename Invoker = decltype(default_invoker)>
  int process_cmdline(
      Cli&&            cli,
      std::string_view command,
      std::string_view executable,
      auto             it,
      auto             end,
      auto             state_handler,
      std::size_t      index   = 1,
      Invoker          invoker = default_invoker)
  {
    static constexpr auto cli_type = remove_cvref(^^Cli);
    parse_trackers<Cli, include_install_completion, max_width, Invoker> trackers{cli, invoker};
    trackers.command = command;
    trackers.program = executable.empty() ? command : executable;
    trackers.index   = index;

    bool        treat_as_argument = false;
    std::size_t current_pos_arg   = 0;
    while(it != end)
    {
      trackers.init_current(*it);
      if(trackers.current.view.empty())
      {
        ++it;
        continue;
      }

      treat_as_argument = false;

      if(trackers.current.is_option())
      {
        // option lookup
        bool found = false;
        template for(constexpr auto o : *trackers.opts)
        {
          auto [short_switch, long_switch] = o.switches;

          // A member with aliases is a single-choice selector: its option and
          // every alias are mutually exclusive spellings of one value.
          bool o_has_alias = false;
          template for(constexpr auto a : *trackers.aliases)
          {
            if constexpr(a.member == o.member)
            {
              o_has_alias = true;
            }
          }

          if((trackers.current.view == *short_switch)
             or (trackers.current.view == *long_switch)
             or
             // counters accepts repeated short switch (ie.: -vvv => counter = 3)
             (o.is_counter()
              and not short_switch->empty()
              and trackers.current.view.starts_with(short_switch)
              and (std::ranges::all_of(trackers.current.view | std::views::drop(2), [&](auto c) {
                    return c == short_switch->at(1);
                  }))))
          {
            if(o_has_alias
               and trackers.opts_track.template is_used<o>()
               and trackers.current.view
               != trackers.opts_track.template spelling<o>())
            {
              trackers.current.first_switch = trackers.opts_track.template spelling<o>();
              trackers.state                = parsing_state::mutually_exclusive;
              state_handler(trackers);
              return 1;
            }
            if constexpr(plays_role(o, "--help", ^^help_option))
            {
              if(show_help)
              {
                usage_of<cli_type, include_install_completion, max_width>(trackers.program);
              }
              return 0;
            }
            else if constexpr(
                plays_role(o, "--version", ^^version_option)
                and not command_version_of<cli_type>().empty())
            {
              version_of(trackers.program, command_version_of<cli_type>());
              return 0;
            }
            else if constexpr(plays_role(o, "--install-completion", ^^install_completion_option))
            {
              std::string_view shell{};
              if(it != end and ++it != end)
              {
                ++trackers.index;
                auto next = std::string_view{*it};
                if(not next.empty() and next[0] != '-')
                {
                  shell = next;
                  ++it;
                  ++trackers.index;
                }
              }
              return install_completion(trackers.program, shell);
            }
            else if constexpr(plays_role(o, "--show-completion", ^^show_completion_option))
            {
              std::string_view shell{};
              if(it != end and ++it != end)
              {
                ++trackers.index;
                auto next = std::string_view{*it};
                if(not next.empty() and next[0] != '-')
                {
                  shell = next;
                  ++it;
                  ++trackers.index;
                }
              }
              return emit_completion(trackers.program, shell);
            }
            else
            {
              if constexpr(o.is_deprecated())
              {
                deprecation_warning(trackers.current.view, o.deprecation_message());
              }
              constexpr auto type      = o.type();
              using T                  = [:type:];
              T&             target    = cli.[:o.member:];
              constexpr auto validator = validator_of(o.member);
              // A flag or counter is set by presence, never parsed from a
              // value, so a validator on one could never run — refused rather
              // than silently ignored.
              if constexpr(validator != meta::null and (type == ^^bool or o.is_counter()))
              {
                const_assert(
                    false, "a flag or counter carries no value to validate, drop the validator",
                    o.source_location());
              }
              // The same reasoning leaves a separator on one of those with
              // nothing to split: refused, not ignored.
              if constexpr(o.separator() != '\0' and (type == ^^bool or o.is_counter()))
              {
                const_assert(
                    false, "a flag or counter parses no value to split, drop the separator",
                    o.source_location());
              }
              if constexpr(type == ^^bool)
              {
                target = true;
              }
              else
              {
                if constexpr(o.is_counter())
                {
                  if constexpr(meta::is_template_instance_of(type, ^^std::optional))
                  {
                    if(not target.has_value())
                    {
                      target.emplace();
                    }
                    target.value() +=
                        std::ranges::count(trackers.current.view, short_switch->at(1));
                  }
                  else
                  {
                    target += T(std::ranges::count(trackers.current.view, short_switch->at(1)));
                  }
                }
                else
                {
                  if(it != end)
                  {
                    ++it;
                  }
                  // The end check comes before the dereference, not after it.
                  // Written the other way round, `--option` as the last element
                  // of argv read one past the end of the range and crashed, for
                  // every option that takes a value.
                  if(it == end)
                  {
                    trackers.state = parsing_state::missing_option_value;
                    state_handler(trackers);
                    return 1;
                  }
                  trackers.current.value_view = std::string_view{*it};
                  trackers.state              = parsing_state::option_value_check;
                  state_handler(trackers);
                  ++trackers.index;

                  if constexpr(seq_c<T>)
                  {
                    // separator splits token into elements
                    constexpr char   sep  = o.separator();
                    std::string_view rest = trackers.current.value_view;
                    while(not rest.empty())
                    {
                      constexpr auto npos = std::string_view::npos;

                      const auto at    = sep == '\0' ? npos : rest.find(sep);
                      const auto piece = at == npos ? rest : rest.substr(0, at);
                      rest             = at == npos ? std::string_view{} : rest.substr(at + 1);
                      if(piece.empty())
                      {
                        continue;
                      }
                      auto parsed = reflex::parse_strict<typename T::value_type>(piece);
                      if(not parsed)
                      {
                        trackers.current.parse_error = parsed.error();
                        trackers.state               = parsing_state::invalid_option_value;
                        state_handler(trackers);
                        return 1;
                      }
                      if constexpr(validator != meta::null)
                      {
                        if(auto checked = value_validator<validator>::check(parsed.value(), cli);
                           not checked)
                        {
                          trackers.current.validation_error = std::move(checked).error();
                          trackers.state                    = parsing_state::invalid_option_value;
                          state_handler(trackers);
                          return 1;
                        }
                      }
                      target.push_back(std::move(parsed).value());
                    }
                  }
                  else
                  {
                    if constexpr(o.separator() != '\0')
                    {
                      const_assert(
                          false,
                          "'.separated_by()' needs a container member, spell the member "
                          "std::vector<T>",
                          o.source_location());
                    }
                    auto parsed = reflex::parse_strict<T>(trackers.current.value_view);
                    if(not parsed)
                    {
                      trackers.current.parse_error = parsed.error();
                      trackers.state               = parsing_state::invalid_option_value;
                      state_handler(trackers);
                      return 1;
                    }
                    if constexpr(validator != meta::null)
                    {
                      if(auto checked = value_validator<validator>::check(parsed.value(), cli);
                         not checked)
                      {
                        trackers.current.validation_error = std::move(checked).error();
                        trackers.state                    = parsing_state::invalid_option_value;
                        state_handler(trackers);
                        return 1;
                      }
                    }
                    target = std::move(parsed).value();
                  }
                }
              }
              trackers.opts_track.template mark_used<o>(trackers.current.view);
            }

            found = true;
            break;
          }
          template for(constexpr auto a : *trackers.aliases)
          {
            if constexpr(a.member == o.member)
            {
              constexpr std::string_view as = *a.s;
              constexpr std::string_view al = *a.l;
              if((not as.empty() and trackers.current.view == as)
                 or (not al.empty() and trackers.current.view == al))
              {
                if(trackers.opts_track.template is_used<o>()
                   and trackers.current.view
                   != trackers.opts_track.template spelling<o>())
                {
                  trackers.current.first_switch = trackers.opts_track.template spelling<o>();
                  trackers.state                = parsing_state::mutually_exclusive;
                  state_handler(trackers);
                  return 1;
                }
                constexpr std::string_view deprecation = alias_deprecation_of(a, o);
                if(not deprecation.empty())
                {
                  deprecation_warning(trackers.current.view, deprecation);
                }
                constexpr auto value = alias_value_of<a.annotation>();
                cli.[:o.member:]     = value;
                trackers.opts_track.template mark_used<o>(trackers.current.view);
                found = true;
                break;
              }
            }
          }
          if(found)
          {
            break;
          }
        }
        if(!found)
        {
          // In completion mode, a bare '-' is an option probe and should list
          // available switches instead of being consumed as a positional string.
          if constexpr(not show_help /*and not show_version*/)
          {
            if(trackers.current.view == "-")
            {
              trackers.state = parsing_state::unknown_option;
              state_handler(trackers);
              return 1;
            }
          }

          // If a positional argument is still expected, accept values prefixed with '-'
          // (for example negative numbers) as arguments instead of unknown options.
          if(current_pos_arg < trackers.args->size())
          {
            treat_as_argument = true;
          }
          else
          {
            trackers.state = parsing_state::unknown_option;
            state_handler(trackers);
            return 1;
          }
        }
      }

      if((not trackers.current.is_option()) or treat_as_argument)
      {
        template for(constexpr auto cmd : *trackers.cmds)
        {
          if(trackers.current.view == cmd.display_name())
          {
            if constexpr(cmd.is_deprecated())
            {
              deprecation_warning(trackers.current.view, cmd.deprecation_message());
            }
            trackers.cmds_track.template mark_used<cmd>();
            // tokens are all parsed
            if(int rc = apply_environment(cli, trackers, state_handler); rc != 0)
            {
              return rc;
            }
            if constexpr(requires { cli.template operator()<cmd.member>(); })
            {
              // groups may want initialization call
              cli.template operator()<cmd.member>();
            }
            else if constexpr(requires { cli(); })
            {
              cli();
            }
            if(it != end)
            {
              ++it;
            }
            trackers.state = parsing_state::completion_check;
            if(state_handler(trackers) != 0)
            {
              return 1;
            }
            ++trackers.index;
            auto sub_command = std::format("{} {}", trackers.program, trackers.current.view);
            if constexpr(is_function(cmd.member))
            {
              // The parameters are the sub-command, so they get an aggregate of
              // their own and the parent is carried to the call by the invoker.
              command_args<cmd.member> sub_args{};
              return process_cmdline<show_help, false, max_width>(
                  sub_args, sub_command, trackers.program, it, end, state_handler, trackers.index,
                  member_invoker<cmd.member>(cli));
            }
            else
            {
              return process_cmdline<show_help, false, max_width>(
                  cli.[:cmd.member:], sub_command, trackers.program, it, end, state_handler,
                                    trackers.index);
            }
          }
        }

        // assume argument
        bool found = false;
        template for(constexpr auto ii : std::views::iota(std::size_t(0), trackers.args->size()))
        {
          if(ii >= current_pos_arg)
          {
            ++current_pos_arg;
            constexpr auto arg       = argument_info{trackers.args->at(ii)};
            constexpr auto type      = arg.type();
            constexpr auto validator = validator_of(arg.member);
            using T                  = [:type:];
            T& target                = cli.[:arg.member:];
            trackers.args_track.template mark_used<arg>();

            if constexpr(seq_c<T>)
            {
              const_assert(
                  ii == trackers.args->size() - 1, "repeated arguments must be last",
                  arg.source_location());
              do
              {
                // consume all remaining arguments
                auto view = std::string_view(*it);
                if(view.empty())
                {
                  continue;
                }
                trackers.current.view = view;
                auto parsed           = reflex::parse_strict<typename T::value_type>(view);
                if(not parsed)
                {
                  trackers.current.parse_error = parsed.error();
                  trackers.state               = parsing_state::invalid_argument_value;
                  state_handler(trackers);
                  return 1;
                }
                if constexpr(validator != meta::null)
                {
                  if(auto checked = value_validator<validator>::check(parsed.value(), cli);
                     not checked)
                  {
                    trackers.current.validation_error = std::move(checked).error();
                    trackers.state                    = parsing_state::invalid_argument_value;
                    state_handler(trackers);
                    return 1;
                  }
                }
                target.push_back(std::move(parsed).value());
                ++trackers.index;
              } while(++it != end);
            }
            else
            {
              auto view             = std::string_view(*it);
              trackers.current.view = view;
              auto parsed           = reflex::parse_strict<T>(view);
              if(not parsed)
              {
                trackers.current.parse_error = parsed.error();
                trackers.state               = parsing_state::invalid_argument_value;
                state_handler(trackers);
                return 1;
              }
              if constexpr(validator != meta::null)
              {
                if(auto checked = value_validator<validator>::check(parsed.value(), cli);
                   not checked)
                {
                  trackers.current.validation_error = std::move(checked).error();
                  trackers.state                    = parsing_state::invalid_argument_value;
                  state_handler(trackers);
                  return 1;
                }
              }
              target = std::move(parsed).value();
            }
            found = true;
            break;
          }
        }
        if(!found)
        {
          trackers.state = parsing_state::unexpected_argument;
          state_handler(trackers);
          return 1;
        }
      }
      if(it != end)
      {
        ++it;
        ++trackers.index;
      }
    }

    constexpr auto arg_count = trackers.args->size();
    if(current_pos_arg < arg_count)
    {
      template for(constexpr auto ii : std::views::iota(std::size_t(0), trackers.args->size()))
      {
        if(ii >= current_pos_arg)
        {
          constexpr auto arg  = argument_info{trackers.args->at(ii)};
          constexpr auto type = arg.type();
          if constexpr(meta::is_template_instance_of(type, ^^std::optional))
          {
            ++current_pos_arg;
          }
          else
          {
            if(not trackers.missing_arguments.empty())
            {
              trackers.missing_arguments += ", ";
            }
            trackers.missing_arguments += arg.display_name();
          }
        }
      }
      if(not trackers.missing_arguments.empty())
      {
        trackers.state = parsing_state::missing_argument;
        state_handler(trackers);
        return 1;
      }
    }

    if(int rc = apply_environment(cli, trackers, state_handler); rc != 0)
    {
      return rc;
    }

    if constexpr(constexpr auto validator = command_validator_of(cli_type); validator != meta::null)
    {
      if(auto checked = command_validator<validator>::check(cli); not checked)
      {
        trackers.current.validation_error = std::move(checked).error();
        trackers.state                    = parsing_state::command_check;
        if(state_handler(trackers) != 0)
        {
          return 1;
        }
      }
    }

    if constexpr(requires { invoker(cli); })
    {
      trackers.state = parsing_state::completed;
      return state_handler(trackers);
    }
    else
    {
      trackers.state = parsing_state::missing_command;
      state_handler(trackers);
      return 1;
    }
  }

  bool tokenize(str_c auto const& line, std::output_iterator<std::string_view> auto&& out_tokens)
  {
    auto view = std::string_view{line};
    view      = ltrim(view);
    while(not view.empty())
    {
      if(view[0] == '"')
      {
        // Quoted token
        auto end_quote = view.find('"', 1);
        if(end_quote == std::string_view::npos)
        {
          return false;
        }
        out_tokens = view.substr(1, end_quote - 1);
        view.remove_prefix(end_quote + 1);
        view = ltrim(view);
      }
      else
      {
        // Unquoted token
        auto next_space = view.find(' ');
        if(next_space == std::string_view::npos)
        {
          next_space = view.size();
        }
        out_tokens = view.substr(0, next_space);
        view.remove_prefix(next_space);
        view = ltrim(view);
      }
    }
    return true;
  }
  } // namespace detail
} // namespace reflex::cli
