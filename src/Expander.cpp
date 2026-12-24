#include "Expander.h"
#include "Exception.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
    using Datum_Utility::BooleanDatum;
    using Datum_Utility::CharacterDatum;
    using Datum_Utility::Datum;
    using Datum_Utility::Datum_Type;
    using Datum_Utility::IntegerDatum;
    using Datum_Utility::NilAccessor;
    using Datum_Utility::PairDatum;
    using Datum_Utility::RationalNumberDatum;
    using Datum_Utility::StringDatum;
    using Datum_Utility::SymbolDatum;

    bool is_symbol(const Datum& value)
    {
        return value.getType() == Datum_Type::D_Symbol;
    }

    bool is_named(const Datum& value, const std::string& name)
    {
        return is_symbol(value) &&
               static_cast<const SymbolDatum&>(*value.base).value == name;
    }

    bool is_ellipsis(const Datum& value)
    {
        return is_named(value, "...");
    }

    const std::string& symbol_name(const Datum& value)
    {
        if (!is_symbol(value))
            throw SchemeException::Expander_Error("expected a symbol");
        return static_cast<const SymbolDatum&>(*value.base).value;
    }

    Datum make_symbol(const std::string& name)
    {
        return Datum(std::make_shared<SymbolDatum>(name));
    }

    Datum make_boolean(bool value)
    {
        return Datum(std::make_shared<BooleanDatum>(value));
    }

    const std::pair<Datum, Datum>& pair_of(const Datum& value)
    {
        return static_cast<const PairDatum&>(*value.base).value;
    }

    struct ListElement {
        Datum value;
        Datum next;
        bool repeated;
    };

    // Split one element off a list and consume a following ellipsis marker.
    ListElement split_head(const Datum& list)
    {
        const auto& [value, tail] = pair_of(list);
        if (tail.getType() == Datum_Type::D_Pair &&
            is_ellipsis(pair_of(tail).first))
            return {value, pair_of(tail).second, true};
        return {value, tail, false};
    }

    Datum make_pair(Datum first, Datum rest)
    {
        return Datum(std::make_shared<PairDatum>(
            std::make_pair(std::move(first), std::move(rest))));
    }

    Datum make_list(const std::vector<Datum>& elements)
    {
        Datum result = NilAccessor::nil_datum();
        for (auto it = elements.rbegin(); it != elements.rend(); ++it)
            result = make_pair(*it, result);
        return result;
    }

    std::vector<Datum> to_proper_list(const Datum& input, const std::string& context)
    {
        std::vector<Datum> elements;
        Datum current = input;
        while (current.getType() == Datum_Type::D_Pair) {
            const auto& pair = pair_of(current);
            elements.push_back(pair.first);
            current = pair.second;
        }
        if (current.getType() != Datum_Type::D_NIL)
            throw SchemeException::Expander_Error(context + " must be a proper list");
        return elements;
    }

    Datum make_begin(const std::vector<Datum>& expressions)
    {
        std::vector<Datum> form{make_symbol("begin")};
        form.insert(form.end(), expressions.begin(), expressions.end());
        return make_list(form);
    }

    bool datum_equal(const Datum& left, const Datum& right)
    {
        if (left.getType() != right.getType())
            return false;

        switch (left.getType()) {
            case Datum_Type::D_Boolean:
                return static_cast<const BooleanDatum&>(*left.base).value ==
                       static_cast<const BooleanDatum&>(*right.base).value;
            case Datum_Type::D_Integer:
                return static_cast<const IntegerDatum&>(*left.base).value ==
                       static_cast<const IntegerDatum&>(*right.base).value;
            case Datum_Type::D_Rational: {
                const auto& l = static_cast<const RationalNumberDatum&>(*left.base).value;
                const auto& r = static_cast<const RationalNumberDatum&>(*right.base).value;
                return l.first == r.first && l.second == r.second;
            }
            case Datum_Type::D_Character:
                return static_cast<const CharacterDatum&>(*left.base).value ==
                       static_cast<const CharacterDatum&>(*right.base).value;
            case Datum_Type::D_String:
                return static_cast<const StringDatum&>(*left.base).value ==
                       static_cast<const StringDatum&>(*right.base).value;
            case Datum_Type::D_Symbol:
                return static_cast<const SymbolDatum&>(*left.base).value ==
                       static_cast<const SymbolDatum&>(*right.base).value;
            case Datum_Type::D_Pair:
                return datum_equal(pair_of(left).first, pair_of(right).first) &&
                       datum_equal(pair_of(left).second, pair_of(right).second);
            case Datum_Type::D_NIL:
            case Datum_Type::D_Void:
                return true;
            default:
                return false;
        }
    }

    using DepthMap = std::unordered_map<std::string, std::size_t>;
    using Literals = std::unordered_set<std::string>;

    // A leaf is stored directly. A depth-d capture is a d-level list of leaves.
    using Captures = std::unordered_map<std::string, Datum>;

    bool merge_capture(Captures& target, const std::string& name, Datum value)
    {
        const auto found = target.find(name);
        if (found == target.end()) {
            target.emplace(name, std::move(value));
            return true;
        }
        return datum_equal(found->second, value);
    }

    void collect_variables(const Datum& value, const DepthMap& depths,
                           std::vector<std::string>& result)
    {
        if (is_symbol(value)) {
            const std::string& name = symbol_name(value);
            if (depths.contains(name) &&
                std::find(result.begin(), result.end(), name) == result.end())
                result.push_back(name);
            return;
        }
        if (value.getType() == Datum_Type::D_Pair) {
            collect_variables(pair_of(value).first, depths, result);
            collect_variables(pair_of(value).second, depths, result);
        }
    }

    // Record each pattern variable's ellipsis depth without building a separate
    // pattern AST. The same map also identifies variables in repeated matches.
    void scan_pattern(const Datum& pattern, std::size_t depth,
                      const Literals& literals, DepthMap& depths)
    {
        if (is_symbol(pattern)) {
            const std::string& name = symbol_name(pattern);
            if (name == "...")
                throw SchemeException::Expander_Error(
                    "ellipsis has no preceding pattern");
            if (name == "_" || literals.contains(name))
                return;

            const auto [it, inserted] = depths.emplace(name, depth);
            if (!inserted && it->second != depth)
                throw SchemeException::Expander_Error(
                    "pattern variable appears at different ellipsis depths: " + name);
            return;
        }
        if (pattern.getType() != Datum_Type::D_Pair)
            return;

        Datum current = pattern;
        while (current.getType() == Datum_Type::D_Pair) {
            auto [element, next, repeated] = split_head(current);
            scan_pattern(element, depth + (repeated ? 1u : 0u), literals, depths);
            current = std::move(next);
        }
        if (current.getType() != Datum_Type::D_NIL)
            scan_pattern(current, depth, literals, depths);
    }

    void validate_template(const Datum& templ, const DepthMap& depths,
                           std::size_t level)
    {
        if (is_symbol(templ)) {
            const std::string& name = symbol_name(templ);
            if (name == "...")
                throw SchemeException::Expander_Error(
                    "ellipsis has no preceding template");
            const auto found = depths.find(name);
            if (found != depths.end() && found->second > level)
                throw SchemeException::Expander_Error(
                    "pattern variable used with too few ellipses: " + name);
            return;
        }
        if (templ.getType() != Datum_Type::D_Pair)
            return;

        Datum current = templ;
        while (current.getType() == Datum_Type::D_Pair) {
            auto [element, next, repeated] = split_head(current);

            if (repeated) {
                std::vector<std::string> variables;
                collect_variables(element, depths, variables);
                const bool has_driver = std::any_of(
                    variables.begin(), variables.end(),
                    [&](const std::string& name) { return depths.at(name) > level; });
                if (!has_driver)
                    throw SchemeException::Expander_Error(
                        "too many ellipses in template");
                validate_template(element, depths, level + 1);
            } else {
                if (is_ellipsis(element))
                    throw SchemeException::Expander_Error(
                        "ellipsis has no preceding template");
                validate_template(element, depths, level);
            }
            current = std::move(next);
        }
        if (current.getType() != Datum_Type::D_NIL)
            validate_template(current, depths, level);
    }

    using Binding = std::pair<Datum, Datum>;

    std::vector<Binding> parse_bindings(const Datum& input, const std::string& context)
    {
        std::vector<Binding> bindings;
        std::unordered_set<std::string> names;
        for (const Datum& binding : to_proper_list(input, context + " bindings")) {
            const auto parts = to_proper_list(binding, context + " binding");
            if (parts.size() != 2)
                throw SchemeException::Expander_Error(
                    context + " binding must contain a name and an initializer");
            if (!is_symbol(parts[0]))
                throw SchemeException::Expander_Error(
                    context + " binding name must be a symbol");
            const std::string& name = symbol_name(parts[0]);
            if (!names.insert(name).second)
                throw SchemeException::Expander_Error(
                    context + " has a duplicate binding: " + name);
            bindings.emplace_back(parts[0], parts[1]);
        }
        return bindings;
    }
}

namespace Expander {
    struct MacroRule {
        Datum pattern;
        DepthMap depths;
        Datum replacement;
    };

    struct MacroDefinition {
        Literals literals;
        std::vector<MacroRule> rules;
    };

    struct Expander::Impl {
        struct TemplateContext {
            const Captures& captures;
            const DepthMap& depths;
            std::unordered_map<std::string, std::string> introduced;
            std::vector<std::size_t> indices;

            TemplateContext(const Captures& captured, const DepthMap& variable_depths)
                : captures(captured), depths(variable_depths) {}
        };

        std::uint64_t fresh_counter = 0;
        std::unordered_map<std::string, MacroDefinition> macros;
        std::unordered_map<std::string, std::string> aliases;
        bool definition_section_open = true;

        std::string fresh_identifier(const char* purpose)
        {
            return std::string("\x1F") + purpose + "-" +
                   std::to_string(fresh_counter++);
        }

        std::string canonical_name(const std::string& name) const
        {
            std::string current = name;
            for (std::size_t hops = 0; hops < 32; ++hops) {
                const auto found = aliases.find(current);
                if (found == aliases.end())
                    break;
                current = found->second;
            }
            return current;
        }

        bool keyword_is(const Datum& value, const char* name) const
        {
            return is_symbol(value) &&
                   canonical_name(symbol_name(value)) == name;
        }

        // -----------------------------------------------------------------
        // Built-in derived forms
        // -----------------------------------------------------------------

        Datum expand_let(const std::vector<Datum>& items)
        {
            if (items.size() < 3)
                throw SchemeException::Expander_Error(
                    "let requires bindings and a body");
            const auto bindings = parse_bindings(items[1], "let");
            std::vector<Datum> formals;
            std::vector<Datum> arguments;
            for (const auto& [name, initializer] : bindings) {
                formals.push_back(name);
                arguments.push_back(initializer);
            }
            std::vector<Datum> lambda{make_symbol("lambda"), make_list(formals)};
            lambda.insert(lambda.end(), items.begin() + 2, items.end());
            std::vector<Datum> call{make_list(lambda)};
            call.insert(call.end(), arguments.begin(), arguments.end());
            return make_list(call);
        }

        Datum expand_letrec(const std::vector<Datum>& items)
        {
            if (items.size() < 3)
                throw SchemeException::Expander_Error(
                    "letrec requires bindings and a body");
            std::vector<Datum> placeholders;
            std::vector<Datum> assignments;
            for (const auto& [name, initializer] : parse_bindings(items[1], "letrec")) {
                placeholders.push_back(make_list({name, make_boolean(false)}));
                assignments.push_back(
                    make_list({make_symbol("set!"), name, initializer}));
            }
            std::vector<Datum> let{make_symbol("let"), make_list(placeholders)};
            let.insert(let.end(), assignments.begin(), assignments.end());
            let.insert(let.end(), items.begin() + 2, items.end());
            return make_list(let);
        }

        Datum expand_cond(const std::vector<Datum>& items)
        {
            Datum result = make_list(
                {make_symbol("if"), make_boolean(false), make_boolean(false)});
            for (std::size_t i = items.size(); i-- > 1;) {
                const auto clause = to_proper_list(items[i], "cond clause");
                if (clause.empty())
                    throw SchemeException::Expander_Error("cond clause cannot be empty");

                if (keyword_is(clause[0], "else")) {
                    if (i + 1 != items.size())
                        throw SchemeException::Expander_Error(
                            "cond else clause must be last");
                    if (clause.size() < 2)
                        throw SchemeException::Expander_Error(
                            "cond else clause requires a body");
                    result = make_begin(
                        std::vector<Datum>(clause.begin() + 1, clause.end()));
                    continue;
                }

                const Datum& test = clause[0];
                if (clause.size() == 1) {
                    const Datum temporary = make_symbol(fresh_identifier("cond-temp"));
                    result = make_list(
                        {make_symbol("let"), make_list({make_list({temporary, test})}),
                         make_list({make_symbol("if"), temporary, temporary, result})});
                } else if (keyword_is(clause[1], "=>")) {
                    if (clause.size() != 3)
                        throw SchemeException::Expander_Error(
                            "cond => clause requires exactly one receiver");
                    const Datum temporary = make_symbol(fresh_identifier("cond-temp"));
                    result = make_list(
                        {make_symbol("let"), make_list({make_list({temporary, test})}),
                         make_list({make_symbol("if"), temporary,
                                    make_list({clause[2], temporary}), result})});
                } else {
                    result = make_list(
                        {make_symbol("if"), test,
                         make_begin(std::vector<Datum>(clause.begin() + 1, clause.end())),
                         result});
                }
            }
            return result;
        }

        Datum expand_and(const std::vector<Datum>& items)
        {
            if (items.size() == 1)
                return make_boolean(true);
            if (items.size() == 2)
                return items[1];
            std::vector<Datum> rest{make_symbol("and")};
            rest.insert(rest.end(), items.begin() + 2, items.end());
            return make_list({make_symbol("if"), items[1], make_list(rest),
                              make_boolean(false)});
        }

        Datum expand_or(const std::vector<Datum>& items)
        {
            if (items.size() == 1)
                return make_boolean(false);
            if (items.size() == 2)
                return items[1];
            const Datum temporary = make_symbol(fresh_identifier("or-temp"));
            std::vector<Datum> rest{make_symbol("or")};
            rest.insert(rest.end(), items.begin() + 2, items.end());
            return make_list(
                {make_symbol("let"), make_list({make_list({temporary, items[1]})}),
                 make_list({make_symbol("if"), temporary, temporary,
                            make_list(rest)})});
        }

        // -----------------------------------------------------------------
        // syntax-rules matching: direct interpretation of the pattern datum
        // -----------------------------------------------------------------

        std::optional<Captures> match_pattern(
            Datum pattern, Datum input, Captures captures,
            const DepthMap& depths, const Literals& literals)
        {
            if (is_symbol(pattern)) {
                const std::string& name = symbol_name(pattern);
                if (name == "_")
                    return captures;
                if (literals.contains(name)) {
                    if (!is_symbol(input) ||
                        canonical_name(symbol_name(input)) != name)
                        return std::nullopt;
                    return captures;
                }

                const auto found = captures.find(name);
                if (found == captures.end()) {
                    captures.emplace(name, input);
                    return captures;
                }
                if (!datum_equal(found->second, input))
                    return std::nullopt;
                return captures;
            }

            if (pattern.getType() != Datum_Type::D_Pair) {
                if (datum_equal(pattern, input))
                    return captures;
                return std::nullopt;
            }

            while (pattern.getType() == Datum_Type::D_Pair) {
                auto [element, next, repeated] = split_head(pattern);

                if (!repeated) {
                    if (input.getType() != Datum_Type::D_Pair)
                        return std::nullopt;
                    const auto& input_pair = pair_of(input);
                    auto matched = match_pattern(element, input_pair.first,
                                                 std::move(captures), depths, literals);
                    if (!matched)
                        return std::nullopt;
                    captures = std::move(*matched);
                    input = input_pair.second;
                    pattern = std::move(next);
                    continue;
                }

                // Try longer repetitions first, exactly like the previous CPS
                // matcher. tails[n] is the input after consuming n elements.
                std::vector<Datum> tails{input};
                while (tails.back().getType() == Datum_Type::D_Pair)
                    tails.push_back(pair_of(tails.back()).second);
                std::vector<std::string> variables;
                collect_variables(element, depths, variables);

                for (std::size_t count = tails.size() - 1;; --count) {
                    Captures combined = captures;
                    std::vector<Captures> per_iteration;
                    per_iteration.reserve(count);
                    bool ok = true;
                    for (std::size_t i = 0; i < count; ++i) {
                        auto one = match_pattern(element, pair_of(tails[i]).first,
                                                 Captures{}, depths, literals);
                        if (!one) {
                            ok = false;
                            break;
                        }
                        per_iteration.push_back(std::move(*one));
                    }
                    for (std::size_t i = 0; ok && i < variables.size(); ++i) {
                        std::vector<Datum> sequence;
                        sequence.reserve(per_iteration.size());
                        for (const Captures& iteration : per_iteration) {
                            const auto found = iteration.find(variables[i]);
                            if (found == iteration.end()) {
                                ok = false;
                                break;
                            }
                            sequence.push_back(found->second);
                        }
                        if (ok)
                            ok = merge_capture(combined, variables[i], make_list(sequence));
                    }
                    if (ok) {
                        auto suffix = match_pattern(next, tails[count],
                                                    std::move(combined), depths, literals);
                        if (suffix)
                            return suffix;
                    }
                    if (count == 0)
                        break;
                }
                return std::nullopt;
            }
            return match_pattern(pattern, input, std::move(captures), depths, literals);
        }

        // -----------------------------------------------------------------
        // Template instantiation and hygiene aliases
        // -----------------------------------------------------------------

        static Datum descend_capture(
            const Datum& capture, const std::vector<std::size_t>& indices,
            std::size_t levels, const std::string& name)
        {
            Datum current = capture;
            for (std::size_t level = 0; level < levels; ++level) {
                std::size_t offset = indices[level];
                while (offset > 0 && current.getType() == Datum_Type::D_Pair) {
                    current = pair_of(current).second;
                    --offset;
                }
                if (offset > 0 || current.getType() != Datum_Type::D_Pair)
                    throw SchemeException::Expander_Error(
                        "invalid repetition structure for pattern variable: " + name);
                current = pair_of(current).first;
            }
            return current;
        }

        Datum captured_datum(const std::string& name, std::size_t depth,
                             TemplateContext& context)
        {
            const auto found = context.captures.find(name);
            if (found == context.captures.end())
                throw SchemeException::Expander_Error(
                    "missing capture for pattern variable: " + name);
            if (context.indices.size() < depth)
                throw SchemeException::Expander_Error(
                    "pattern variable used with too few ellipses: " + name);
            return descend_capture(found->second, context.indices, depth, name);
        }

        std::size_t template_repetition_length(
            const Datum& subtemplate, TemplateContext& context)
        {
            std::vector<std::string> variables;
            collect_variables(subtemplate, context.depths, variables);
            const std::size_t level = context.indices.size();
            std::optional<std::size_t> length;
            for (const std::string& name : variables) {
                const std::size_t depth = context.depths.at(name);
                if (depth <= level)
                    continue;
                const auto found = context.captures.find(name);
                if (found == context.captures.end())
                    throw SchemeException::Expander_Error(
                        "missing capture for pattern variable: " + name);
                Datum capture = descend_capture(
                    found->second, context.indices, level, name);
                std::size_t count = 0;
                while (capture.getType() == Datum_Type::D_Pair) {
                    ++count;
                    capture = pair_of(capture).second;
                }
                if (capture.getType() != Datum_Type::D_NIL)
                    throw SchemeException::Expander_Error(
                        "pattern variable used at the wrong ellipsis depth: " + name);
                if (!length.has_value())
                    length = count;
                else if (*length != count)
                    throw SchemeException::Expander_Error(
                        "repeated template variables have different lengths");
            }
            if (!length.has_value())
                throw SchemeException::Expander_Error(
                    "too many ellipses in template");
            return *length;
        }

        Datum instantiate(const Datum& templ, TemplateContext& context,
                          bool quoted = false)
        {
            if (is_symbol(templ)) {
                const std::string& name = symbol_name(templ);
                const auto variable = context.depths.find(name);
                if (variable != context.depths.end())
                    return captured_datum(name, variable->second, context);
                if (name == "...")
                    throw SchemeException::Expander_Error(
                        "ellipsis has no preceding template");
                if (quoted)
                    return templ;

                const auto existing = context.introduced.find(name);
                if (existing != context.introduced.end())
                    return make_symbol(existing->second);
                const std::string generated = fresh_identifier("macro");
                context.introduced.emplace(name, generated);
                aliases.insert_or_assign(generated, name);
                return make_symbol(generated);
            }
            if (templ.getType() != Datum_Type::D_Pair)
                return templ;

            const auto& pair = pair_of(templ);
            if (!quoted && is_named(pair.first, "quote") &&
                !context.depths.contains("quote")) {
                // Quoted data keeps its spelling, but pattern variables inside it
                // are still substituted.
                Datum quote_symbol = instantiate(pair.first, context);
                Datum quoted_tail = instantiate(pair.second, context, true);
                return make_pair(std::move(quote_symbol), std::move(quoted_tail));
            }
            return instantiate_list(templ, context, quoted);
        }

        Datum instantiate_list(const Datum& list, TemplateContext& context, bool quoted)
        {
            std::vector<Datum> elements;
            Datum current = list;
            while (current.getType() == Datum_Type::D_Pair) {
                auto [element, next, repeated] = split_head(current);

                if (repeated) {
                    const std::size_t count =
                        template_repetition_length(element, context);
                    for (std::size_t i = 0; i < count; ++i) {
                        context.indices.push_back(i);
                        elements.push_back(instantiate(element, context, quoted));
                        context.indices.pop_back();
                    }
                } else {
                    if (is_ellipsis(element))
                        throw SchemeException::Expander_Error(
                            "ellipsis has no preceding template");
                    elements.push_back(instantiate(element, context, quoted));
                }
                current = std::move(next);
            }
            Datum result = NilAccessor::nil_datum();
            if (current.getType() != Datum_Type::D_NIL)
                result = instantiate(current, context, quoted);
            for (auto it = elements.rbegin(); it != elements.rend(); ++it)
                result = make_pair(*it, result);
            return result;
        }

        Datum apply_macro(const MacroDefinition& macro, const Datum& invocation)
        {
            const Datum& arguments = pair_of(invocation).second;
            for (const MacroRule& rule : macro.rules) {
                auto captures = match_pattern(rule.pattern, arguments, Captures{},
                                              rule.depths, macro.literals);
                if (!captures)  
                    continue;
                TemplateContext context(*captures, rule.depths);
                return expand(instantiate(rule.replacement, context));
            }
            throw SchemeException::Expander_Error(
                "macro invocation did not match any syntax-rules pattern");
        }

        void add_macro(const Datum& form)
        {
            const auto items = to_proper_list(form, "define-syntax");
            if (items.size() != 3)
                throw SchemeException::Expander_Error(
                    "define-syntax requires a name and a transformer");
            if (!is_symbol(items[1]))
                throw SchemeException::Expander_Error("macro name must be a symbol");

            const std::string& macro_name = symbol_name(items[1]);
            const auto transformer =
                to_proper_list(items[2], "syntax-rules transformer");
            if (transformer.size() < 3 || !is_named(transformer[0], "syntax-rules"))
                throw SchemeException::Expander_Error(
                    "define-syntax expects a syntax-rules transformer");

            MacroDefinition definition;
            for (const Datum& literal :
                to_proper_list(transformer[1], "syntax-rules literals")) {
                if (!is_symbol(literal))
                    throw SchemeException::Expander_Error(
                        "syntax-rules literal must be a symbol");
                const std::string& name = symbol_name(literal);
                if (!definition.literals.insert(name).second)
                    throw SchemeException::Expander_Error(
                        "duplicate syntax-rules literal: " + name);
            }

            for (std::size_t i = 2; i < transformer.size(); ++i) {
                const auto rule_parts =
                    to_proper_list(transformer[i], "syntax-rules rule");
                if (rule_parts.size() != 2)
                    throw SchemeException::Expander_Error(
                        "syntax-rules rule requires a pattern and a template");
                const Datum& whole_pattern = rule_parts[0];
                if (whole_pattern.getType() != Datum_Type::D_Pair)
                    throw SchemeException::Expander_Error(
                        "syntax-rules pattern must be a list");
                const auto& pattern_pair = pair_of(whole_pattern);
                if (!is_symbol(pattern_pair.first))
                    throw SchemeException::Expander_Error(
                        "syntax-rules pattern must begin with a keyword");

                MacroRule rule{pattern_pair.second, {}, rule_parts[1]};
                scan_pattern(rule.pattern, 0, definition.literals, rule.depths);
                validate_template(rule.replacement, rule.depths, 0);
                definition.rules.push_back(std::move(rule));
            }
            macros.insert_or_assign(macro_name, std::move(definition));
        }

        Datum expand(const Datum& expression)
        {
            if (expression.getType() != Datum_Type::D_Pair)
                return expression;
            const auto items = to_proper_list(expression, "expression");
            if (items.empty())
                return expression;

            if (is_symbol(items[0])) {
                const std::string head = canonical_name(symbol_name(items[0]));
                if (head == "let")
                    return expand(expand_let(items));
                if (head == "letrec")
                    return expand(expand_letrec(items));
                if (head == "cond")
                    return expand(expand_cond(items));
                if (head == "and")
                    return expand(expand_and(items));
                if (head == "or")
                    return expand(expand_or(items));
                if (head == "define-syntax")
                    throw SchemeException::Expander_Error(
                        "define-syntax is only allowed at the top level");

                if (head == "quote") {
                    std::vector<Datum> quoted{make_symbol("quote")};
                    quoted.insert(quoted.end(), items.begin() + 1, items.end());
                    return make_list(quoted);
                }

                auto rebuild = [&](std::size_t first) {
                    std::vector<Datum> result{make_symbol(head)};
                    result.insert(result.end(), items.begin() + 1, items.begin() + first);
                    for (std::size_t i = first; i < items.size(); ++i)
                        result.push_back(expand(items[i]));
                    return make_list(result);
                };
                if (head == "lambda") {
                    if (items.size() < 2)
                        return expression;
                    return rebuild(2);
                }
                if (head == "define") {
                    if (items.size() < 2 ||
                        (!is_symbol(items[1]) &&
                         items[1].getType() != Datum_Type::D_Pair))
                        return expression;
                    return rebuild(2);
                }
                if (head == "set!") {
                    if (items.size() < 2)
                        return expression;
                    return rebuild(2);
                }
                if (head == "if" || head == "begin")
                    return rebuild(1);

                const auto macro = macros.find(head);
                if (macro != macros.end())
                    return apply_macro(macro->second, expression);
            }

            std::vector<Datum> expanded;
            expanded.reserve(items.size());
            for (const Datum& item : items)
                expanded.push_back(expand(item));
            return make_list(expanded);
        }
    };

    Expander::Expander() : impl_(std::make_unique<Impl>()) {}
    Expander::~Expander() = default;
    Expander::Expander(Expander&&) noexcept = default;
    Expander& Expander::operator=(Expander&&) noexcept = default;

    std::optional<Datum_Utility::Datum>
    Expander::expand_top_level(const Datum_Utility::Datum& datum)
    {
        bool is_macro_definition = false;
        bool is_value_definition = false;
        if (datum.getType() == Datum_Type::D_Pair) {
            const Datum& head = pair_of(datum).first;
            if (is_symbol(head)) {
                is_macro_definition = is_named(head, "define-syntax");
                is_value_definition = is_named(head, "define");
            }
        }
        if (is_macro_definition) {
            if (!impl_->definition_section_open)
                throw SchemeException::Expander_Error(
                    "define-syntax is only allowed in the top-level definition section");
            impl_->add_macro(datum);
            return std::nullopt;
        }
        if (!is_value_definition)
            impl_->definition_section_open = false;
        return impl_->expand(datum);
    }

    void Expander::register_aliases(Frame::CompileEnv& compile_env) const
    {
        for (const auto& [generated, original] : impl_->aliases)
            compile_env.add_alias(generated, original);
    }
}
