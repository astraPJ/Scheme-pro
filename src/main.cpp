// Bonus 选择：选项 A — 尾递归（proper tail recursion）

#include "Analyzer.h"
#include "Evaluator.h"
#include "Expander.h"
#include "Reader.h"

#include <cctype>
#include <cstdio>
#include <exception>
#include <iostream>
#include <memory>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
    using Datum_Utility::Datum;
    using Datum_Utility::Datum_Type;

    bool is_interactive_input()
    {
#ifdef _WIN32
        return _isatty(_fileno(stdin)) != 0;
#else
        return isatty(fileno(stdin)) != 0;
#endif
    }

    bool skip_trivia(Reader::CharStream& input)
    {
        while (input.peek() != -1) {
            const int character = input.peek();
            if (std::isspace(static_cast<unsigned char>(character))) {
                input.get();
            } else if (character == ';') {
                while (input.peek() != -1 && input.get() != '\n') {}
            } else {
                return true;
            }
        }
        return false;
    }
}

int main()
{
    const bool interactive = is_interactive_input();

    Frame::CompileEnv compile_env;
    Expander::Expander expander;
    const std::shared_ptr<Frame::Env> runtime_env =
        Evaluator::make_global_environment(compile_env);
    Reader::CharStream input(std::cin);

    while (true) {
        if (interactive) {
            std::cout << "scheme> " << std::flush;
        }

        try {
            if (!skip_trivia(input)) {
                break;
            }

            const Datum source = Reader::read_datum(input);
            const auto expanded = expander.expand_top_level(source);
            if (!expanded)
                continue;
            expander.register_aliases(compile_env);
            const AST::ASTNode ast =
                Analyzer::analyze(*expanded, compile_env);
            const Datum value =
                Evaluator::evaluate(*ast.get(), *runtime_env, true);

            if (value.getType() != Datum_Type::D_Void) {
                value.base->write(std::cout);
                std::cout << '\n';
            }
        } catch (const std::exception& error) {
            std::cerr << "Error: " << error.what() << '\n';
        }
    }

    return 0;
}
