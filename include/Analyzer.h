#ifndef SCHEME_PRO_ANALYZER_H
#define SCHEME_PRO_ANALYZER_H

#include "Datum.h"
#include "Evaluator.h"
#include "Frame.h"

#include <memory>


namespace AST {
    class ASTNodeBase {
    public:
        virtual ~ASTNodeBase() = default;
        virtual Evaluator::EvalResult eval(Frame::Env&, bool tail_position) const = 0;
    };

    class ASTNode {
    public:
        std::shared_ptr<ASTNodeBase> root;
        ASTNode(ASTNodeBase*);
        explicit ASTNode(std::shared_ptr<ASTNodeBase>);
        ASTNodeBase* operator->() const;
        ASTNodeBase& operator*() const;
        [[nodiscard]] ASTNodeBase* get() const;
    };
}

namespace Analyzer {
    AST::ASTNode analyze(const Datum_Utility::Datum&, Frame::CompileEnv&);
}

#endif
