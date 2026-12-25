#include "Analyzer.h"
#include "Exception.h"

#include <utility>
#include <algorithm>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace AST {
    ASTNode::ASTNode(ASTNodeBase* value) : root(value) {}
    ASTNode::ASTNode(std::shared_ptr<ASTNodeBase> value) : root(std::move(value)) {}
    ASTNodeBase* ASTNode::operator->() const { return root.get(); }
    ASTNodeBase& ASTNode::operator*() const { return *root; }
    ASTNodeBase* ASTNode::get() const { return root.get(); }
}

namespace {

    Datum_Utility::Datum void_datum()
    {
        return Datum_Utility::Datum(
            std::make_shared<Datum_Utility::VoidDatum>());
    }

    bool is_false(const Datum_Utility::Datum& value)
    {
        if (value.getType() != Datum_Utility::Datum_Type::D_Boolean)
            return false;

        return !static_cast<const Datum_Utility::BooleanDatum&>(
            *value.base).value;
    }

}

namespace{

    class VariableNode final : public AST::ASTNodeBase {
        int depth_;
        int slot_;

    public:
        VariableNode(int depth, int slot) :depth_(depth), slot_(slot) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool) const override 
        {
            return Evaluator::EvalResult(env.get(depth_, slot_));
        }
    };


    class LiteralNode final : public AST::ASTNodeBase {
        Datum_Utility::Datum value_;

    public:
        explicit LiteralNode(Datum_Utility::Datum value) : value_(std::move(value)) {}
        Evaluator::EvalResult eval(Frame::Env&, bool) const override {
            return Evaluator::EvalResult(value_);
        }
    };


    class QuoteNode final : public AST::ASTNodeBase {
        Datum_Utility::Datum datum_;

    public:
        explicit QuoteNode(Datum_Utility::Datum datum) : datum_(std::move(datum)) {}
        Evaluator::EvalResult eval(Frame::Env&, bool) const override {
            return Evaluator::EvalResult(datum_);
        }
    };


    class IfNode final : public AST::ASTNodeBase {
        AST::ASTNode test_;
        AST::ASTNode consequent_;
        std::optional<AST::ASTNode> alternative_;

    public:
        IfNode(AST::ASTNode test, AST::ASTNode consequent, std::optional<AST::ASTNode> alternative = std::nullopt)
            : test_(std::move(test)), consequent_(std::move(consequent)),alternative_(std::move(alternative))
        {}

        Evaluator::EvalResult eval(Frame::Env& env,
                               bool tail_position) const override
        {
            const auto condition = Evaluator::evaluate(*test_.get(), env, false);

            if (!is_false(condition))
                return consequent_.get()->eval(env, tail_position);

            if (alternative_.has_value())
                return alternative_->get()->eval(env, tail_position);

            return Evaluator::EvalResult(void_datum());
        }
    };


    class SetNode final : public AST::ASTNodeBase {
        int depth_;
        int slot_;
        AST::ASTNode value_;

    public:
        SetNode(int depth, int slot, AST::ASTNode value)
            : depth_(depth), slot_(slot), value_(std::move(value))
        {}

        Evaluator::EvalResult eval(Frame::Env& env, bool ) const override
        {
            const auto value = Evaluator::evaluate(*value_.get(), env, false);
            env.set(depth_, slot_, value);
            return Evaluator::EvalResult(void_datum());
        }
    };

    class DefineNode final : public AST::ASTNodeBase {
        int slot_;
        AST::ASTNode initializer_;

    public:
        DefineNode(int slot, AST::ASTNode initializer)
            : slot_(slot), initializer_(std::move(initializer))
        {}

        Evaluator::EvalResult eval(Frame::Env& env, bool ) const override
        {
            env.add(void_datum());
            auto value = Evaluator::evaluate(*initializer_.get(), env, false);
            env.set(0, slot_, value);
            return Evaluator::EvalResult(void_datum());
        }
    };


    class LambdaNode final : public AST::ASTNodeBase {
        std::vector<std::string> parameters_;
        std::optional<std::string> rest_parameter_;
        std::vector<AST::ASTNode> body_;

    public:
        LambdaNode(std::vector<std::string> parameters, std::optional<std::string> rest_parameter, std::vector<AST::ASTNode> body)
        : parameters_(std::move(parameters)), rest_parameter_(std::move(rest_parameter)), body_(std::move(body))
        {}

        Evaluator::EvalResult eval(Frame::Env& env, bool ) const override
        {
            auto closure = std::make_shared<Evaluator::ClosureProcedure>(parameters_, rest_parameter_, body_, env.shared_from_this());
            return Evaluator::EvalResult(Datum_Utility::Datum(std::move(closure)));
        }
    };


    class CallNode final : public AST::ASTNodeBase {
        AST::ASTNode callee_;
        std::vector<AST::ASTNode> arguments_;

    public:
        CallNode(AST::ASTNode callee, std::vector<AST::ASTNode> arguments)
        : callee_(std::move(callee)), arguments_(std::move(arguments))
        {}

        Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override
        {
            auto procedure = Evaluator::evaluate(*callee_.get(), env, false);

            std::vector<Datum_Utility::Datum> arguments;
            arguments.reserve(arguments_.size());

            for ( const auto& argument : arguments_)
            arguments.push_back( Evaluator::evaluate(*argument.get(), env, false));

            if (tail_position) {
                return Evaluator::EvalResult::tail_call(
                    std::move(procedure),
                    std::move(arguments),
                    env.shared_from_this());
            }

            return Evaluator::EvalResult( Evaluator::apply(procedure, arguments, env));
        }
    };


    class BeginNode final : public AST::ASTNodeBase {
        std::vector<AST::ASTNode> expressions_;

    public:
        explicit BeginNode(std::vector<AST::ASTNode> expressions)
            : expressions_(std::move(expressions))
        {}  

        Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override
        {
            for (std::size_t i = 0; i + 1 < expressions_.size(); ++i)
                (void)Evaluator::evaluate(*expressions_[i].get(), env, false);
            return expressions_.back().get()->eval(env, tail_position);
        }
    };
}

namespace{
    using Datum_Utility::Datum;
    using Datum_Utility::Datum_Type;
    using Analyzer::analyze;

    AST::ASTNode analyze_variable(const std::string& name, Frame::CompileEnv& env)
    {
        auto [depth, slot] = env.resolve(name);
        if (depth < 0)
            throw SchemeException::Analyzer_Error("unbound variable: " + name);
        return AST::ASTNode(std::make_shared<VariableNode>(depth, slot));
    }
    
    AST::ASTNode analyze_quote(const std::vector<Datum>& items, Frame::CompileEnv&)
    {
        if (items.size() != 2)
            throw SchemeException::Incorrect_Form("quote requires exactly one argument");
        return AST::ASTNode(std::make_shared<QuoteNode>(items[1]));
    }

    AST::ASTNode analyze_if(const std::vector<Datum>& items, Frame::CompileEnv& env)
    {
        if (items.size() != 3 && items.size() != 4)
            throw SchemeException::Incorrect_Form("invalid if form");

        auto test = analyze(items[1], env);
        auto consequent = analyze(items[2], env);
        std::optional<AST::ASTNode> alternative;
        if (items.size() == 4)
            alternative = analyze(items[3], env);
        return AST::ASTNode(std::make_shared<IfNode>(std::move(test), std::move(consequent), std::move(alternative)));
    }
    
    AST::ASTNode analyze_begin(const std::vector<Datum>& items, Frame::CompileEnv& env)
    {
        if (items.size() < 2)
            throw SchemeException::Incorrect_Form("empty begin");

        std::vector<AST::ASTNode> expressions;
        for (std::size_t i = 1; i < items.size(); ++i)
            expressions.push_back(analyze(items[i], env));
        return AST::ASTNode(std::make_shared<BeginNode>(std::move(expressions)));
    }

    bool is_symbol(const Datum& value)
    {
        return value.getType() == Datum_Type::D_Symbol;
    }

    const std::string& symbol_name(const Datum& value)
    {
        if (!is_symbol(value))
            throw SchemeException::Incorrect_Form("expected a symbol");
        return static_cast<const Datum_Utility::SymbolDatum&>(*value.base).value;
    }

    AST::ASTNode analyze_set(const std::vector<Datum>& items, Frame::CompileEnv& env)
    {

        if (items.size() != 3 || !is_symbol(items[1]))
            throw SchemeException::Incorrect_Form("invalid set! form");

        const std::string& name = symbol_name(items[1]);
        const auto [depth, slot] = env.resolve(name);

        if (depth < 0)
            throw SchemeException::Analyzer_Error("set! cannot modify an unbound variable: " + name);

        auto value = analyze(items[2], env);
        return AST::ASTNode(std::make_shared<SetNode>(depth, slot, std::move(value)));
    }

    AST::ASTNode analyze_call(const std::vector<Datum>& items, Frame::CompileEnv& env)
    {
        auto callee = analyze(items[0], env);

        std::vector<AST::ASTNode> arguments;
        arguments.reserve(items.size() - 1);
        for (std::size_t i = 1; i < items.size(); ++i)
            arguments.push_back(analyze(items[i], env));

        return AST::ASTNode(std::make_shared<CallNode>(std::move(callee), std::move(arguments)));
    }

    struct ParsedFormals {
        std::vector<std::string> fixed;
        std::optional<std::string> rest;
    };

    ParsedFormals parse_formals(const Datum& formals)
    {
        ParsedFormals result;
        std::unordered_set<std::string> seen;

        // (lambda args body...)
        if (is_symbol(formals)) {
            result.rest = symbol_name(formals);
            return result;
        }
        
        // (lambda () body...)
        if (formals.getType() == Datum_Type::D_NIL)
            return result;

        Datum current = formals;

        while (current.getType() == Datum_Type::D_Pair) {
            const auto& pair = static_cast<const Datum_Utility::PairDatum&>(*current.base);

            if (!is_symbol(pair.value.first))
                throw SchemeException::Incorrect_Form("lambda formal must be a symbol");

            const std::string& name = symbol_name(pair.value.first);
            if (!seen.insert(name).second)
                throw SchemeException::Incorrect_Form("duplicate lambda formal: " + name);
            result.fixed.push_back(name);
            current = pair.value.second;
        }
        // 没有剩余形参。
        if (current.getType() == Datum_Type::D_NIL)
            return result;

        // (lambda (a b . rest) body...)
        if (is_symbol(current)) {
            const std::string& name = symbol_name(current);

            if (!seen.insert(name).second)
                throw SchemeException::Incorrect_Form("duplicate lambda formal: " + name);

            result.rest = name;
            return result;
        }

        throw SchemeException::Incorrect_Form("invalid lambda formals");
    }

    AST::ASTNode analyze_lambda_parts(const Datum& formals, const std::vector<Datum>& items, std::size_t body_start, Frame::CompileEnv& env)
    {
        if (body_start >= items.size())
            throw SchemeException::Incorrect_Form("lambda requires at least one body expression");

        ParsedFormals parsed = parse_formals(formals);

        std::vector<std::string> slots = parsed.fixed;
        if (parsed.rest.has_value())
            slots.push_back(*parsed.rest);

        Frame::CompileEnv child_env(&env, slots);
        std::vector<AST::ASTNode> body;

        for (std::size_t i = body_start; i < items.size(); ++i)
            body.push_back(analyze(items[i], child_env));

        return AST::ASTNode(std::make_shared<LambdaNode>(std::move(parsed.fixed), std::move(parsed.rest), std::move(body)));
    }

    AST::ASTNode analyze_lambda(const std::vector<Datum>& items, Frame::CompileEnv& env)
    {
        if (items.size() < 3)
            throw SchemeException::Incorrect_Form("lambda requires formals and a body");

        return analyze_lambda_parts(items[1], items, 2, env);
    }

    AST::ASTNode analyze_define(const std::vector<Datum>& items, Frame::CompileEnv& env)
    {
        if (!env.is_global())
            throw SchemeException::Analyzer_Error("define is only allowed at top level");

        if (items.size() < 3)
            throw SchemeException::Incorrect_Form("invalid define form");

        std::string name;
        bool is_function_shorthand = false;
        std::optional<Datum> formals;

        if (is_symbol(items[1])) {
            if (items.size() != 3)
                throw SchemeException::Incorrect_Form("variable define requires exactly two arguments");
            name = symbol_name(items[1]);
        } else if (items[1].getType() == Datum_Type::D_Pair) {
            const auto& target = static_cast<const Datum_Utility::PairDatum&>(*items[1].base);

            if (!is_symbol(target.value.first))
                throw SchemeException::Incorrect_Form("define procedure name must be a symbol");

            name = symbol_name(target.value.first);
            formals = target.value.second;
            is_function_shorthand = true;
        } else {
            throw SchemeException::Incorrect_Form("invalid define target");
        }

        const auto duplicate = std::find(env.local_vars.begin(), env.local_vars.end(), name);
        if (duplicate != env.local_vars.end())
            throw SchemeException::Double_Definition("duplicate definition: " + name);

    // 先预留全局槽位，使递归函数能在自己的函数体中看到自己。
        const auto [depth, slot] = env.add(name);
        (void)depth;

        try {
            if (is_function_shorthand) {
                auto initializer = analyze_lambda_parts(*formals, items, 2, env);

            return AST::ASTNode(std::make_shared<DefineNode>(slot, std::move(initializer)));
        }

        auto initializer = analyze(items[2], env);
        return AST::ASTNode(std::make_shared<DefineNode>(slot, std::move(initializer)));

        } catch (...) {
        env.remove_last();
        throw;
        }
    }

    std::vector<Datum> to_proper_list(const Datum& input, const std::string& context)
{
    std::vector<Datum> elements;
    Datum current = input;

    while (current.getType() == Datum_Type::D_Pair) {
        const auto& pair =
            static_cast<const Datum_Utility::PairDatum&>(*current.base);
        elements.push_back(pair.value.first);
        current = pair.value.second;
    }

    if (current.getType() != Datum_Type::D_NIL)
        throw SchemeException::Incorrect_Form(
            context + " must be a proper list");

    return elements;
}

    AST::ASTNode analyze_pair(const Datum& input, Frame::CompileEnv& env)
    {
    auto items = to_proper_list(input, "expression");

    if (items.empty())
        throw SchemeException::Incorrect_Form("empty application");

    if (is_symbol(items[0])) {
        const std::string& head = symbol_name(items[0]);

        if (head == "quote")  return analyze_quote(items, env);
        if (head == "if")     return analyze_if(items, env);
        if (head == "begin")  return analyze_begin(items, env);
        if (head == "define") return analyze_define(items, env);
        if (head == "set!")   return analyze_set(items, env);
        if (head == "lambda") return analyze_lambda(items, env);
    }

    return analyze_call(items, env);
}

}

namespace Analyzer {
    AST::ASTNode analyze(const Datum_Utility::Datum& input, Frame::CompileEnv& env)
    {
        using Datum_Utility::Datum_Type;

        switch (input.getType()) {
            case Datum_Type::D_Boolean:
            case Datum_Type::D_Integer:
            case Datum_Type::D_Rational:
            case Datum_Type::D_Character:
            case Datum_Type::D_String:
                return AST::ASTNode(std::make_shared<LiteralNode>(input));
            
            case Datum_Type::D_Symbol:{
                const auto& symbol = static_cast<const Datum_Utility::SymbolDatum&>(*input.base);
                return analyze_variable(symbol.value, env);
            }
            
            case Datum_Type::D_Pair:
                return analyze_pair(input, env);

            default:
                throw SchemeException::Incorrect_Form("datum cannot be used as an expression");
            
        }
    }
}
