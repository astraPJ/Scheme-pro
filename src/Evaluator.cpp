#include "Evaluator.h"
#include "Analyzer.h"

#include <ostream>
#include <stdexcept>
#include <utility>

namespace {
    [[noreturn]] void evaluation_not_implemented()
    {
        throw std::logic_error("TODO Evaluation: evaluator is not implemented");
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
    EvalResult PrimitiveProcedure::apply(const std::vector<Datum>&, Env&) const
    {
        // TODO Evaluation: validate arguments and invoke the primitive.
        evaluation_not_implemented();
    }

    ClosureProcedure::ClosureProcedure(std::vector<std::string> parameters,
                                       std::optional<std::string> rest_parameter,
                                       std::vector<ASTNode> body,
                                       std::shared_ptr<Env> captured_environment)
        : ProcedureDatum(Datum_Type::D_Closure), parameters(std::move(parameters)),
          rest_parameter(std::move(rest_parameter)), body(std::move(body)),
          captured_environment(std::move(captured_environment)) {}
    EvalResult ClosureProcedure::apply(const std::vector<Datum>&, Env&) const
    {
        // TODO Evaluation: bind arguments in the captured lexical environment.
        evaluation_not_implemented();
    }

    Datum evaluate(const ASTNodeBase&, Env&, bool)
    {
        // TODO Evaluation: evaluate an AST, including tail calls if implemented.
        evaluation_not_implemented();
    }

    Datum apply(const Datum&, const std::vector<Datum>&, Env&)
    {
        // TODO Evaluation: validate and invoke a procedure.
        evaluation_not_implemented();
    }

    std::shared_ptr<Env> make_global_environment(CompileEnv&)
    {
        // TODO Evaluation: install primitive names and values in matching slots.
        evaluation_not_implemented();
    }
}
