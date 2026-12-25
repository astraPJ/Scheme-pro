#include "Evaluator.h"
#include "Analyzer.h"
#include "Exception.h"
#include <iostream>
#include <ostream>
#include <stdexcept>
#include <utility>
#include <numeric>
#include <cstdint>
#include <limits>

namespace {
    using Datum_Utility::BooleanDatum;
    using Datum_Utility::CharacterDatum;
    using Datum_Utility::Datum;
    using Datum_Utility::Datum_Type;
    using Datum_Utility::IntegerDatum;
    using Datum_Utility::PairDatum;
    using Datum_Utility::RationalNumberDatum;
    using Datum_Utility::StringDatum;
    using Datum_Utility::SymbolDatum;
    using Datum_Utility::VoidDatum;
    struct Rational {
        std::int64_t numerator;
        std::int64_t denominator;
    };

    Rational normalize_rational(Rational value)
    {
        if (value.denominator == 0)
            throw SchemeException::Evaluator_Error("division by zero");

        if (value.denominator < 0) {
            value.numerator = -value.numerator;
            value.denominator = -value.denominator;
        }

        const std::int64_t divisor =
            std::gcd(value.numerator, value.denominator);
        value.numerator /= divisor;
        value.denominator /= divisor;

        const std::int64_t minimum = std::numeric_limits<int>::min();
        const std::int64_t maximum = std::numeric_limits<int>::max();

        if (value.numerator < minimum || value.numerator > maximum ||
            value.denominator < 1 || value.denominator > maximum) {
            throw SchemeException::Evaluator_Error("numeric result out of range");
        }

        return value;
    }

    Datum rational_to_datum(const Rational& value)
    {
        if (value.denominator == 1) {
            return Datum(std::make_shared<IntegerDatum>(
                static_cast<int>(value.numerator)));
        }

        return Datum(std::make_shared<RationalNumberDatum>(
            std::make_pair(static_cast<int>(value.numerator),
                           static_cast<int>(value.denominator))));
    }

    Rational datum_to_rational(const Datum& value)
    {
        if (value.getType() == Datum_Type::D_Integer) {
            const auto& integer =
                static_cast<const IntegerDatum&>(*value.base);
            return {static_cast<std::int64_t>(integer.value), 1};
        }

        if (value.getType() == Datum_Type::D_Rational) {
            const auto& rational =
                static_cast<const RationalNumberDatum&>(*value.base);

            if (rational.value.second <= 0)
                throw SchemeException::Evaluator_Error("invalid rational number");

            return {static_cast<std::int64_t>(rational.value.first),
                    static_cast<std::int64_t>(rational.value.second)};
        }

        throw SchemeException::Unexpected_Type("expected a number");
    }

    void require_minimum_arguments(const std::vector<Datum>& arguments,
                                   std::size_t minimum,
                                   const char* name)
    {
        if (arguments.size() < minimum) {
            throw SchemeException::Evaluator_Error(
                std::string(name) + " expects at least " +std::to_string(minimum) + " argument(s)");
        }
    }

    void require_exact_arguments(const std::vector<Datum>& arguments,
                                 std::size_t expected,
                                 const char* name)
    {
        if (arguments.size() != expected) {
            throw SchemeException::Evaluator_Error(
                std::string(name) + " expects " + std::to_string(expected) +
                " argument(s)");
        }
    }

    Datum make_boolean(bool value)
    {
        return Datum(std::make_shared<BooleanDatum>(value));
    }

    Datum make_void()
    {
        return Datum(std::make_shared<VoidDatum>());
    }

    Datum make_pair(const Datum& car, const Datum& cdr)
    {
        return Datum(std::make_shared<PairDatum>(std::make_pair(car, cdr)));
    }

    Datum make_list(const std::vector<Datum>& values)
    {
        Datum result = Datum_Utility::NilAccessor::nil_datum();

        for (std::size_t i = values.size(); i > 0; --i)
            result = make_pair(values[i - 1], result);

        return result;
    }

    const PairDatum& require_pair(const Datum& value, const char* name)
    {
        if (value.getType() != Datum_Type::D_Pair) {
            throw SchemeException::Unexpected_Type(
                std::string(name) + " expects a pair");
        }

        return static_cast<const PairDatum&>(*value.base);
    }

    bool is_false_value(const Datum& value)
    {
        return value.getType() == Datum_Type::D_Boolean &&
               !static_cast<const BooleanDatum&>(*value.base).value;
    }

    bool is_proper_list(const Datum& value)
    {
        Datum current = value;

        while (current.getType() == Datum_Type::D_Pair) {
            current =
                static_cast<const PairDatum&>(*current.base).value.second;
        }

        return current.getType() == Datum_Type::D_NIL;
    }

    bool eq_value(const Datum& left, const Datum& right)
    {
        const Datum_Type left_type = left.getType();
        const Datum_Type right_type = right.getType();

        if (left_type == Datum_Type::D_Integer &&
            right_type == Datum_Type::D_Integer) {
            return static_cast<const IntegerDatum&>(*left.base).value ==
                   static_cast<const IntegerDatum&>(*right.base).value;
        }

        if (left_type == Datum_Type::D_Boolean &&
            right_type == Datum_Type::D_Boolean) {
            return static_cast<const BooleanDatum&>(*left.base).value ==
                   static_cast<const BooleanDatum&>(*right.base).value;
        }

        if (left_type == Datum_Type::D_Symbol &&
            right_type == Datum_Type::D_Symbol) {
            return static_cast<const SymbolDatum&>(*left.base).value ==
                   static_cast<const SymbolDatum&>(*right.base).value;
        }

        // 其他类型，包括有理数、字符、Pair、字符串和过程，都按对象身份比较。
        return left.base == right.base;
    }

    bool equal_value(const Datum& left, const Datum& right)
    {
        const Datum_Type left_type = left.getType();
        const Datum_Type right_type = right.getType();

        const bool left_is_number =
            left_type == Datum_Type::D_Integer ||
            left_type == Datum_Type::D_Rational;
        const bool right_is_number =
            right_type == Datum_Type::D_Integer ||
            right_type == Datum_Type::D_Rational;

        if (left_is_number || right_is_number) {
            if (!left_is_number || !right_is_number)
                return false;

            const Rational a = datum_to_rational(left);
            const Rational b = datum_to_rational(right);
            return a.numerator * b.denominator ==
                   b.numerator * a.denominator;
        }

        if (left_type != right_type)
            return false;

        switch (left_type) {
            case Datum_Type::D_Boolean:
                return static_cast<const BooleanDatum&>(*left.base).value ==
                       static_cast<const BooleanDatum&>(*right.base).value;
            case Datum_Type::D_Character:
                return static_cast<const CharacterDatum&>(*left.base).value ==
                       static_cast<const CharacterDatum&>(*right.base).value;
            case Datum_Type::D_String:
                return static_cast<const StringDatum&>(*left.base).value ==
                       static_cast<const StringDatum&>(*right.base).value;
            case Datum_Type::D_Symbol:
                return static_cast<const SymbolDatum&>(*left.base).value ==
                       static_cast<const SymbolDatum&>(*right.base).value;
            case Datum_Type::D_Pair: {
                const auto& a = static_cast<const PairDatum&>(*left.base).value;
                const auto& b = static_cast<const PairDatum&>(*right.base).value;
                return equal_value(a.first, b.first) &&
                       equal_value(a.second, b.second);
            }
            case Datum_Type::D_NIL:
                return true;
            case Datum_Type::D_Primitive:
            case Datum_Type::D_Closure:
            case Datum_Type::D_Void:
                return left.base == right.base;
            case Datum_Type::D_Integer:
            case Datum_Type::D_Rational:
                return true;
        }

        return false;
    }
    //------------------------------------------------------
    Datum primitive_add(const std::vector<Datum>& arguments)
    {
        Rational result{0, 1};
        for (const Datum& argument : arguments) {
            const Rational value = datum_to_rational(argument);
            result = normalize_rational({
                result.numerator * value.denominator + value.numerator * result.denominator,
                result.denominator * value.denominator
            });
        }
        return rational_to_datum(result);
    }

    Datum primitive_subtract(const std::vector<Datum>& arguments)
    {
        require_minimum_arguments(arguments, 1, "-");
        Rational result = datum_to_rational(arguments.front());
        if (arguments.size() == 1) {
            return rational_to_datum(normalize_rational({-result.numerator, result.denominator}));
        }

        for (std::size_t i = 1; i < arguments.size(); ++i) {
            const Rational right = datum_to_rational(arguments[i]);
            result = normalize_rational({
                result.numerator * right.denominator -right.numerator * result.denominator,
                result.denominator * right.denominator
            });
        }
        return rational_to_datum(result);
    }

    Datum primitive_multiply(const std::vector<Datum>& arguments)
    {
        Rational result{1, 1};

        for (const Datum& argument : arguments) {
            const Rational value = datum_to_rational(argument);
            result = normalize_rational({
                result.numerator * value.numerator,
                result.denominator * value.denominator
            });
        }

        return rational_to_datum(result);
    }

    Datum primitive_divide(const std::vector<Datum>& arguments)
    {
        require_minimum_arguments(arguments, 1, "/");
        if (arguments.size() == 1) {
            const Rational value = datum_to_rational(arguments.front());
            return rational_to_datum(
                normalize_rational({value.denominator, value.numerator}));
        }

        Rational result = datum_to_rational(arguments.front());

        for (std::size_t i = 1; i < arguments.size(); ++i) {
            const Rational right = datum_to_rational(arguments[i]);
            result = normalize_rational({
                result.numerator * right.denominator,
                result.denominator * right.numerator
            });
        }

        return rational_to_datum(result);
    }

    enum class NumericRelation {
        Equal,
        Less,
        Greater,
        LessEqual,
        GreaterEqual
    };

    Datum compare_numbers(const std::vector<Datum>& arguments,
                        NumericRelation relation,
                        const char* name)
    {
        require_minimum_arguments(arguments, 2, name);

        std::vector<Rational> numbers;
        numbers.reserve(arguments.size());

        for (const Datum& argument : arguments)
            numbers.push_back(datum_to_rational(argument));

        for (std::size_t i = 1; i < numbers.size(); ++i) {
            const Rational& left = numbers[i - 1];
            const Rational& right = numbers[i];

            const std::int64_t lhs = left.numerator * right.denominator;
            const std::int64_t rhs = right.numerator * left.denominator;

            bool holds = false;
            switch (relation) {
                case NumericRelation::Equal:
                    holds = (lhs == rhs);
                    break;
                case NumericRelation::Less:
                    holds = (lhs < rhs);
                    break;
                case NumericRelation::Greater:
                    holds = (lhs > rhs);
                    break;
                case NumericRelation::LessEqual:
                    holds = (lhs <= rhs);
                    break;
                case NumericRelation::GreaterEqual:
                    holds = (lhs >= rhs);
                    break;
            }

            if (!holds)
                return Datum(std::make_shared<BooleanDatum>(false));
        }

        return Datum(std::make_shared<BooleanDatum>(true));
    }

    Datum primitive_numeric_equal(const std::vector<Datum>& arguments)
    {
        return compare_numbers(arguments, NumericRelation::Equal, "=");
    }

    Datum primitive_less(const std::vector<Datum>& arguments)
    {
        return compare_numbers(arguments, NumericRelation::Less, "<");
    }

    Datum primitive_greater(const std::vector<Datum>& arguments)
    {
        return compare_numbers(arguments, NumericRelation::Greater, ">");
    }

    Datum primitive_less_equal(const std::vector<Datum>& arguments)
    {
        return compare_numbers(arguments, NumericRelation::LessEqual, "<=");
    }

    Datum primitive_greater_equal(const std::vector<Datum>& arguments)
    {
        return compare_numbers(arguments, NumericRelation::GreaterEqual, ">=");
    }

    // ---------- Pair / list 原语 ----------

    Datum primitive_cons(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 2, "cons");
        return make_pair(arguments[0], arguments[1]);
    }

    Datum primitive_car(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "car");
        return require_pair(arguments[0], "car").value.first;
    }

    Datum primitive_cdr(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "cdr");
        return require_pair(arguments[0], "cdr").value.second;
    }

    Datum primitive_list(const std::vector<Datum>& arguments)
    {
        return make_list(arguments);
    }

    // ---------- 谓词 ----------

    Datum primitive_pair_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "pair?");
        return make_boolean(
            arguments[0].getType() == Datum_Type::D_Pair);
    }

    Datum primitive_null_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "null?");
        return make_boolean(
            arguments[0].getType() == Datum_Type::D_NIL);
    }

    Datum primitive_list_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "list?");
        return make_boolean(is_proper_list(arguments[0]));
    }

    Datum primitive_not(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "not");
        return make_boolean(is_false_value(arguments[0]));
    }

    Datum primitive_boolean_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "boolean?");
        return make_boolean(
            arguments[0].getType() == Datum_Type::D_Boolean);
    }

    Datum primitive_number_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "number?");
        const Datum_Type type = arguments[0].getType();
        return make_boolean(
            type == Datum_Type::D_Integer || type == Datum_Type::D_Rational);
    }

    Datum primitive_symbol_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "symbol?");
        return make_boolean(
            arguments[0].getType() == Datum_Type::D_Symbol);
    }

    Datum primitive_eq_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 2, "eq?");
        return make_boolean(eq_value(arguments[0], arguments[1]));
    }

    Datum primitive_equal_p(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 2, "equal?");
        return make_boolean(equal_value(arguments[0], arguments[1]));
    }

    // ---------- 输出原语 ----------

    Datum primitive_write(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 1, "write");
        arguments[0].base->write(std::cout);
        return make_void();
    }

    Datum primitive_newline(const std::vector<Datum>& arguments)
    {
        require_exact_arguments(arguments, 0, "newline");
        std::cout << '\n';
        return make_void();
    }

}

namespace Evaluator {
    EvalResult::EvalResult(Datum value) : result(std::move(value)) {}
    EvalResult::EvalResult(TailCall call) : result(std::move(call)) {}
    EvalResult EvalResult::tail_call(Datum procedure, std::vector<Datum> arguments,
                                     std::shared_ptr<Env> environment)
    {
        return TailCall{std::move(procedure), std::move(arguments), std::move(environment)};
    }

    ProcedureDatum::ProcedureDatum(Datum_Type type) : DatumBase(type) {}
    void ProcedureDatum::write(std::ostream& output) const { output << "#<procedure>"; }

    PrimitiveProcedure::PrimitiveProcedure(
        std::string name, std::function<Datum(const std::vector<Datum>&)> function)
        : ProcedureDatum(Datum_Type::D_Primitive), name(std::move(name)),
          function(std::move(function)) {}
    EvalResult PrimitiveProcedure::apply(const std::vector<Datum>& arguments, Env&) const
    {
        return EvalResult(function(arguments));
    }

    ClosureProcedure::ClosureProcedure(std::vector<std::string> parameters,
                                       std::optional<std::string> rest_parameter,
                                       std::vector<ASTNode> body,
                                       std::shared_ptr<Env> captured_environment)
        : ProcedureDatum(Datum_Type::D_Closure), parameters(std::move(parameters)),
          rest_parameter(std::move(rest_parameter)), body(std::move(body)),
          captured_environment(std::move(captured_environment)) {}
    EvalResult ClosureProcedure::apply(const std::vector<Datum>& arguments, Env&) const
    {
        if (arguments.size() < parameters.size() ||
            (!rest_parameter.has_value() && arguments.size() != parameters.size())) {
            throw SchemeException::Evaluator_Error("wrong number of arguments");
        }

        if (!captured_environment)
            throw SchemeException::Evaluator_Error("closure has no captured environment");

        if (body.empty())
            throw SchemeException::Evaluator_Error("closure has an empty body");

        auto call_env = std::make_shared<Env>(captured_environment);

        for (std::size_t i = 0; i < parameters.size(); ++i)
            call_env->add(arguments[i]);

        if (rest_parameter.has_value()) {
            Datum rest_list = NilAccessor::nil_datum();

            for (std::size_t i = arguments.size(); i > parameters.size(); --i) {
                rest_list = Datum(std::make_shared<PairDatum>(std::make_pair(arguments[i - 1], rest_list)));
            }

            call_env->add(std::move(rest_list));
        }

        for (std::size_t i = 0; i + 1 < body.size(); ++i) {
            (void)Evaluator::evaluate(*body[i].get(), *call_env, false);
        }

        return body.back().get()->eval(*call_env, true);
    }

    namespace {
        Datum finish_evaluation(EvalResult result)
        {
            while (auto* tail = std::get_if<TailCall>(&result.result)) {
                auto callable = std::dynamic_pointer_cast<ProcedureDatum>(
                    tail->procedure.base);

                if (!callable)
                    throw SchemeException::Unexpected_Type(
                        "attempt to call a non-procedure");

                if (!tail->environment)
                    throw SchemeException::Evaluator_Error(
                        "tail call has no environment");

                result = callable->apply(tail->arguments, *tail->environment);
            }

            return std::get<Datum>(result.result);
        }
    }

    Datum evaluate(const ASTNodeBase& node, Env& env, bool tail_position)
    {
        return finish_evaluation(node.eval(env, tail_position));
    }

    Datum apply(const Datum& procedure, const std::vector<Datum>& arguments, Env& env)
    {
        auto callable = std::dynamic_pointer_cast<ProcedureDatum>(procedure.base);

        if (!callable)
            throw SchemeException::Unexpected_Type("attempt to call a non-procedure");

        return finish_evaluation(callable->apply(arguments, env));
    }

    std::shared_ptr<Env> make_global_environment(CompileEnv& compile_env)
    {
        if (!compile_env.is_global())
            throw SchemeException::Evaluator_Error("global environment must start at the root");

        auto runtime_env = std::make_shared<Env>();
        using PrimitiveFunction =
            std::function<Datum(const std::vector<Datum>&)>;

        auto install = [&](const std::string& name,
                           PrimitiveFunction function) {
            const auto [depth, slot] = compile_env.add(name);

            if (depth != 0 || slot != static_cast<int>(runtime_env->slots.size())) {
                throw SchemeException::Evaluator_Error("compile and runtime environments are out of sync");
            }

            runtime_env->add(Datum(std::make_shared<PrimitiveProcedure>(name, std::move(function))));
        };

        install("+",  primitive_add);
        install("-",  primitive_subtract);
        install("*",  primitive_multiply);
        install("/",  primitive_divide);
        install("=",  primitive_numeric_equal);
        install("<",  primitive_less);
        install(">",  primitive_greater);
        install("<=", primitive_less_equal);
        install(">=", primitive_greater_equal);
        install("cons", primitive_cons);
        install("car", primitive_car);
        install("cdr", primitive_cdr);
        install("list", primitive_list);
        install("pair?", primitive_pair_p);
        install("null?", primitive_null_p);
        install("list?", primitive_list_p);
        install("not", primitive_not);
        install("boolean?", primitive_boolean_p);
        install("number?", primitive_number_p);
        install("symbol?", primitive_symbol_p);
        install("eq?", primitive_eq_p);
        install("equal?", primitive_equal_p);
        install("write", primitive_write);
        install("newline", primitive_newline);

        return runtime_env;
    }
}
