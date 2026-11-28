#pragma once

#include "../Parser/AST.hpp"

#include <iosfwd>
#include <string>

namespace wobble
{
enum class DiagnosticSeverity
{
    Error,
    Warning
};

struct Diagnostic
{
    std::string code;
    std::string description;
    SourceLocation location;
};

void writeDiagnostic(std::ostream& output, DiagnosticSeverity severity,
                     const std::string& code, const std::string& description,
                     const SourceLocation& location);
void writeDiagnostic(std::ostream& output, DiagnosticSeverity severity,
                     const Diagnostic& diagnostic);
void writeDiagnosticJson(std::ostream& output, DiagnosticSeverity severity,
                         const Diagnostic& diagnostic);
} // namespace wobble
