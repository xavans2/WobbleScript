#pragma once

#include "../RuntimeValue.hpp"

#include <functional>
#include <string_view>

namespace wobble
{
class ExpressionEvaluator final
{
public:
    using IdentifierReader = std::function<RuntimeValue(std::string_view)>;
    using MemberReader = std::function<RuntimeValue(const RuntimeValue&,std::string_view)>;
    using IndexReader = std::function<RuntimeValue(const RuntimeValue&,const RuntimeValue&)>;

    [[nodiscard]] static RuntimeValue evaluate(std::string_view expression,
        const IdentifierReader& readIdentifier,const MemberReader& readMember,
        const IndexReader& readIndex);
};
} // namespace wobble
