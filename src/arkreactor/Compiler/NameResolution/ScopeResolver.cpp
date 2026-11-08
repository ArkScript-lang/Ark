#include <Ark/Compiler/NameResolution/ScopeResolver.hpp>

#include <queue>
#include <ranges>
#include <algorithm>

#include <Ark/Compiler/Common.hpp>

namespace Ark::internal
{
    struct ScopeAndOrigin
    {
        Import imported_as;
        StaticScope* scope;
    };

    void ScopeResolver::createNew()
    {
        m_scopes.emplace_back(std::make_unique<StaticScope>());
    }

    void ScopeResolver::removeLastScope()
    {
        m_scopes.pop_back();
    }

    void ScopeResolver::createNewNamespace(const std::string& prefix, const std::string& package, const std::vector<Import>& imports)
    {
        m_scopes.emplace_back(std::make_unique<NamespaceScope>(prefix, package, imports));
    }

    std::string ScopeResolver::registerInCurrent(const std::string& name, const bool is_mutable)
    {
        return m_scopes.back()->add(name, is_mutable);
    }

    void ScopeResolver::saveNamespaceAndRemove()
    {
        m_saved_scopes.insert_or_assign(m_scopes.back()->package(), std::move(m_scopes.back()));
        m_scopes.pop_back();
    }

    std::optional<bool> ScopeResolver::isImmutable(const std::string& name) const
    {
        for (const auto& m_scope : std::ranges::reverse_view(m_scopes))
        {
            // todo: bfs lookup?
            if (auto maybe = m_scope->get(name, currentNamespace()->prefix()); maybe.has_value())
                return !maybe.value().is_mutable;
        }
        return std::nullopt;
    }

    bool ScopeResolver::isRegistered(const std::string& name) const
    {
        const std::string origin_namespace = currentNamespace()->prefix();
        return std::ranges::any_of(std::ranges::reverse_view(m_scopes), [&name, &origin_namespace](const auto& scope) {
            // todo: bfs lookup?
            return scope->get(name, origin_namespace).has_value();
        });
    }

    bool ScopeResolver::isInScope(const std::string& name) const
    {
        return m_scopes.back()->get(name, currentNamespace()->prefix()).has_value();
    }

    std::pair<std::optional<QualifyingFailReason>, std::string> ScopeResolver::tryFullyQualifyName(const std::string& name) const
    {
        // todo: move the error handling of the NameResolutionPass here? -> complicated, probably not worth it

        // search in current scope and parent static scopes
        // if nothing, look in other scopes that are in the namespace imports (direct + indirect)
        // filter using the import list (glob, symbols, or prefix)
        const auto [qualified_name, alternatives] = getFullyQualifiedNameInNearestScope(name);

        // in the original algorithm, if we couldn't qualify, we returned the original name as "qualified"
        if (!qualified_name.has_value() && alternatives.empty())
            return std::make_pair(std::nullopt, name);
        if (qualified_name.has_value())
            return std::make_pair(std::nullopt, qualified_name.value());

        // qualified_name does not have a value here, but alternatives has to have at least one element
        // since the empty case is checked a few lines above
        return std::make_pair(alternatives.front().reason, alternatives.front().name);
    }

    StaticScope* ScopeResolver::currentScope() const
    {
        if (!m_scopes.empty()) [[likely]]
            return m_scopes.back().get();
        return nullptr;
    }

    StaticScope* ScopeResolver::currentNamespace() const
    {
        for (const auto& scope : std::ranges::reverse_view(m_scopes))
        {
            if (scope->isNamespace())
                return scope.get();
        }

        // this shouldn't reach, since we MUST have a namespace scope as the first created scope
        // but just in case, let's have a default value
        return m_scopes.front().get();
    }

    QualifiedName ScopeResolver::getFullyQualifiedNameInNearestScope(const std::string& name) const
    {
        const StaticScope* ns = currentNamespace();
        const std::string prefix = ns->prefix();
        const std::string name_prefix = name.substr(0, name.find_first_of(':'));
        const std::string name_suffix = name.substr(name.find_first_of(':') + 1);

        QualifiedName res;

        for (const auto& scope : std::ranges::reverse_view(m_scopes))
        {
            if (auto maybe_fqn = scope->get(name, prefix); maybe_fqn.has_value())
            {
                if (!res.qualified_name.has_value())
                    res.qualified_name = maybe_fqn->name;
            }
        }

        // if we didn't find a FQN for 'name' in the pile of active scopes, try via the import list
        // todo: put this in a separate method
        if (!res.qualified_name)
        {
            // todo: precompute the queue, given the import list
            std::queue<ScopeAndOrigin> queue;
            for (const auto& candidate : ns->imports())
            {
                if (const auto it = m_saved_scopes.find(candidate.package); it != m_saved_scopes.end())
                    queue.push(ScopeAndOrigin { candidate, it->second.get() });
            }

            while (!queue.empty())
            {
                const auto& [imported_as, scope] = queue.front();

                if (auto maybe_fqn = scope->get(name, prefix); maybe_fqn.has_value())
                {
                    if ((imported_as.with_prefix && imported_as.prefix == name_prefix) ||
                        imported_as.is_glob ||
                        std::ranges::find(imported_as.symbols, name) != imported_as.symbols.end() ||
                        (imported_as.prefix == name_prefix && std::ranges::find(imported_as.symbols, name_suffix) != imported_as.symbols.end()))
                    {
                        res.qualified_name = maybe_fqn->name;
                        break;
                    }

                    if (!imported_as.symbols.empty())
                        res.alternatives.emplace_back(QualifiedName::Match { .reason = QualifyingFailReason::NotInSymbolList, .name = maybe_fqn->name });
                    else if (imported_as.with_prefix && imported_as.prefix != name_prefix)
                        res.alternatives.emplace_back(QualifiedName::Match { .reason = QualifyingFailReason::NeedPrefixing, .name = maybe_fqn->name });
                }
                else
                {
                    for (const auto& candidate : scope->imports())
                    {
                        if (const auto it = m_saved_scopes.find(candidate.package); it != m_saved_scopes.end())
                            queue.push(ScopeAndOrigin { candidate, it->second.get() });
                    }
                }

                queue.pop();
            }
        }

        return res;
    }
}
