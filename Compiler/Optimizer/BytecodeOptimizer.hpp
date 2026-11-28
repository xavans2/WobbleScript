#pragma once

#include "../Bytecode/Bytecode.hpp"

#include <cstddef>
#include <string>

namespace wobble
{
enum class OptimizationLevel : unsigned char { O0=0, O1=1, O2=2, O3=3 };

struct OptimizationStatistics
{
    OptimizationLevel level = OptimizationLevel::O0;
    std::size_t originalInstructions = 0;
    std::size_t optimizedInstructions = 0;
    std::size_t removedInstructions = 0;
    std::size_t combinedInstructions = 0;
    std::size_t constantsFolded = 0;
    std::size_t constantsPropagated = 0;
    std::size_t branchesSimplified = 0;
    std::size_t deadInstructionsRemoved = 0;
    std::size_t passesExecuted = 0;
    std::size_t originalBytecodeBytes = 0;
    std::size_t optimizedBytecodeBytes = 0;
    double compilationMilliseconds = 0.0;
    double optimizationMilliseconds = 0.0;
};

struct OptimizationOptions
{
    OptimizationLevel level = OptimizationLevel::O0;
    // Zero selects the level-specific default (8 for O1/O2, 12 for O3).
    std::size_t maximumIterations = 0;
};

class BytecodeOptimizer final
{
public:
    [[nodiscard]] static OptimizationStatistics optimize(Bytecode& bytecode,
                                                          OptimizationOptions options = {});
    [[nodiscard]] static std::string levelName(OptimizationLevel level);
    [[nodiscard]] static OptimizationLevel parseLevel(const std::string& value);
    [[nodiscard]] static std::string formatReport(const OptimizationStatistics& stats,
                                                  bool verbose = false);
};
} // namespace wobble
