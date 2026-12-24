#include "Frame.h"
#include "Exception.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace Frame {
    namespace {
        int depth_to_root(const CompileEnv* environment)
        {
            int depth = 0;
            while (environment->parent) {
                environment = environment->parent;
                ++depth;
            }
            return depth;
        }
    }

    CompileEnv::CompileEnv() : parent(nullptr) {}

    CompileEnv::CompileEnv(CompileEnv* parent, const std::vector<std::string>& local)
        : parent(parent), local_vars(local) {}

    std::pair<int, int> CompileEnv::resolve(const std::string& name) const
    {
        int depth = 0;
        const CompileEnv* environment = this;
        while (environment) {
            const auto found = std::find(environment->local_vars.begin(),
                                         environment->local_vars.end(), name);
            if (found != environment->local_vars.end())
                return {depth, static_cast<int>(found - environment->local_vars.begin())};
            environment = environment->parent;
            ++depth;
        }

        const int root_depth = depth_to_root(this);
        const CompileEnv* root = this;
        while (root->parent) root = root->parent;
        const auto alias = root->introduced_aliases.find(name);
        if (alias != root->introduced_aliases.end()) {
            const auto found = std::find(root->local_vars.begin(), root->local_vars.end(),
                                         alias->second);
            if (found != root->local_vars.end())
                return {root_depth, static_cast<int>(found - root->local_vars.begin())};
        }
        return {-1, -1};
    }

    std::pair<int, int> CompileEnv::add(const std::string& name)
    {
        const int index = static_cast<int>(local_vars.size());
        local_vars.push_back(name);
        return {0, index};
    }

    void CompileEnv::remove_last()
    {
        if (local_vars.empty())
            throw std::logic_error("Cannot remove an empty compile-time frame");
        local_vars.pop_back();
    }

    bool CompileEnv::is_global() const
    {
        return parent == nullptr;
    }

    void CompileEnv::add_alias(const std::string& introduced, const std::string& original)
    {
        CompileEnv* root = this;
        while (root->parent) root = root->parent;
        root->introduced_aliases.insert_or_assign(introduced, original);
    }

    Env::Env(std::shared_ptr<Env> parent_)
        :parent (std::move(parent_))
    {}

    Datum_Utility::Datum Env::get(int depth, int slot) const
    {
        if(depth < 0)
            throw SchemeException::Evaluator_Error("environment depth out of range");

        const Env* frame = this;
        for (int remaining = depth; remaining > 0; --remaining) {
            if (!frame->parent)
                throw SchemeException::Evaluator_Error("environment depth out of range");
            frame = frame->parent.get();
        }

        if (slot < 0 || static_cast<std::size_t>(slot) >= frame->slots.size()) {
            throw SchemeException::Evaluator_Error("environment slot out of range");
        }

        return frame->slots[static_cast<std::size_t>(slot)];
    }

    void Env::set(int depth, int slot, Datum_Utility::Datum value)
    {
        if (depth < 0)
            throw SchemeException::Evaluator_Error("environment depth out of range");

        Env* frame = this;
        for (int remaining = depth; remaining > 0; --remaining) {
            if (!frame->parent)
                throw SchemeException::Evaluator_Error("environment depth out of range");
            frame = frame->parent.get();
        }

        if(slot < 0 ||  static_cast<std::size_t>(slot) >= frame->slots.size()){
            throw SchemeException::Evaluator_Error("environment slot out of range");
        }

        frame->slots[static_cast<std::size_t>(slot)] = std::move(value);
    }

    void Env::add(Datum_Utility::Datum value)
    {
        slots.push_back(std::move(value));
    }
}
