#include "Scope.hpp"

#include <utility>

namespace wobble
{
Scope::Scope(const ScopeKind kind, std::string name, Scope* parent)
    : kind_(kind), name_(std::move(name)), parent_(parent)
{
}

Symbol* Scope::define(Symbol symbol)
{
    const std::string key = symbol.name;
    const auto [iterator, inserted] = symbols_.emplace(key, std::move(symbol));
    return inserted ? &iterator->second : nullptr;
}

Symbol* Scope::lookupLocal(const std::string& name) noexcept
{
    const auto found = symbols_.find(name);
    return found == symbols_.end() ? nullptr : &found->second;
}

const Symbol* Scope::lookupLocal(const std::string& name) const noexcept
{
    const auto found = symbols_.find(name);
    return found == symbols_.end() ? nullptr : &found->second;
}

Symbol* Scope::lookup(const std::string& name) noexcept
{
    if (Symbol* symbol = lookupLocal(name))
    {
        return symbol;
    }
    return parent_ == nullptr ? nullptr : parent_->lookup(name);
}

const Symbol* Scope::lookup(const std::string& name) const noexcept
{
    if (const Symbol* symbol = lookupLocal(name))
    {
        return symbol;
    }
    return parent_ == nullptr ? nullptr : parent_->lookup(name);
}

std::vector<Symbol> Scope::localSymbols() const
{
    std::vector<Symbol> result;result.reserve(symbols_.size());
    for(const auto& [_,symbol]:symbols_)result.push_back(symbol);
    return result;
}

Scope* Scope::findChild(const ScopeKind kind, const std::string& name) noexcept
{
    for (const auto& child : children_)
    {
        if (child->kind_ == kind && child->name_ == name)
        {
            return child.get();
        }
    }
    return nullptr;
}

Scope* Scope::createChild(const ScopeKind kind, std::string name)
{
    children_.push_back(std::make_unique<Scope>(kind, std::move(name), this));
    return children_.back().get();
}
} // namespace wobble
