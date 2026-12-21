#include "Analyzer.h"
#include "Exception.h"

#include <utility>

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
    LambdaNode(std::vector<std::string> parameters,
               std::optional<std::string> rest_parameter,
               std::vector<AST::ASTNode> body)
        : parameters_(std::move(parameters)),
          rest_parameter_(std::move(rest_parameter)),
          body_(std::move(body))
    {}

    Evaluator::EvalResult eval(Frame::Env& env,
                               bool /*tail_position*/) const override
    {
        auto closure = std::make_shared<Evaluator::ClosureProcedure>(
            parameters_,
            rest_parameter_,
            body_,
            env.shared_from_this());

        return Evaluator::EvalResult(
            Datum_Utility::Datum(std::move(closure)));
    }
};//need to learn more about closure.


    class CallNode final : public AST::ASTNodeBase {
        AST::ASTNode callee_;
        std::vector<AST::ASTNode> arguments_;

    public:
        CallNode(AST::ASTNode callee, std::vector<AST::ASTNode> arguments)
        : callee_(std::move(callee)), arguments_(std::move(arguments))
        {}

        Evaluator::EvalResult eval(Frame::Env& env, bool ) const override
        {
            const auto procedure = Evaluator::evaluate(*callee_.get(), env, false);

            std::vector<Datum_Utility::Datum> arguments;
            arguments.reserve(arguments_.size());

            for ( const auto& argument : arguments_)
            arguments.push_back( Evaluator::evaluate(*argument.get(), env, false));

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
    AST::ASTNode analyze_variable(const std::string& name, Frame::CompileEnv& env)
    {
        auto [depth, slot] = env.resolve(name);
        if (depth < 0) {
            throw SchemeException::Analyzer_Error("unbound variable: " + name);
        }
        return AST::ASTNode(std::make_shared<VariableNode>(depth, slot));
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

            
        }
    }
}
