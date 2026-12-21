#ifndef SCHEME_PRO_EXPANDER_H
#define SCHEME_PRO_EXPANDER_H

#include "Datum.h"
#include "Frame.h"

#include <memory>
#include <optional>

namespace Expander {
    class Expander {
        // Private implementation and state shared by successive top-level forms.
        // Define Impl in Expander.cpp; its representation is part of the task.
        struct Impl;
        std::unique_ptr<Impl> impl_;
    public:
        Expander();
        ~Expander();
        Expander(Expander&&) noexcept;
        Expander& operator=(Expander&&) noexcept;
        Expander(const Expander&) = delete;
        Expander& operator=(const Expander&) = delete;

        // Expand one top-level datum, or return nullopt for a macro definition.
        std::optional<Datum_Utility::Datum> expand_top_level(const Datum_Utility::Datum&);
        // Make definition-site aliases from expansion available to the Analyzer.
        void register_aliases(Frame::CompileEnv&) const;
    };
}

#endif
