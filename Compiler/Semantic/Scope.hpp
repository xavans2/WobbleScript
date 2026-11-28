#pragma once

#include "Symbol.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace wobble
{
enum class ScopeKind
{
    Global,
    Namespace,
    Class,
    Function,
    Block
};

class Scope final
{
public:
    Scope(ScopeKind kind, std::string name, Scope* parent = nullptr);

    [[nodiscard]] ScopeKind kind() const noexcept { return kind_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] Scope* parent() const noexcept { return parent_; }

    [[nodiscard]] Symbol* define(Symbol symbol);
    [[nodiscard]] Symbol* lookupLocal(const std::string& name) noexcept;
    [[nodiscard]] const Symbol* lookupLocal(const std::string& name) const noexcept;
    [[nodiscard]] Symbol* lookup(const std::string& name) noexcept;
    [[nodiscard]] const Symbol* lookup(const std::string& name) const noexcept;
    [[nodiscard]] std::vector<Symbol> localSymbols() const;

    [[nodiscard]] Scope* findChild(ScopeKind kind, const std::string& name) noexcept;
    [[nodiscard]] Scope* createChild(ScopeKind kind, std::string name);

private:
    ScopeKind kind_;
    std::string name_;
    Scope* parent_;
    std::unordered_map<std::string, Symbol> symbols_;
    std::vector<std::unique_ptr<Scope>> children_;
};
} // namespace wobble
