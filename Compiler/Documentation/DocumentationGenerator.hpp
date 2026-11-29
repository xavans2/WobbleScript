#pragma once

#include "../Parser/AST.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace wobble::docs
{
struct DocumentationOptions
{
    std::string projectName = "WobbleScript";
    std::string description;
    std::string version;
    std::string author;
    std::string homepage;
    std::string theme = "auto";
    std::filesystem::path outputDirectory = "docs";
    std::filesystem::path templatePath;
    std::vector<std::string> formats{"markdown"};
    std::vector<std::string> includedNamespaces;
    std::vector<std::string> navigation;
    std::vector<std::filesystem::path> sourceDirectories;
    std::vector<std::string> excludePatterns;
    bool includePrivate = false;
    bool warnUndocumented = false;
    bool includeBuiltins = false;
    bool validateExamples = false;
};

struct DocumentationDiagnostic
{
    std::string code;
    std::string message;
    SourceLocation location;
};

struct DocumentationParameter
{
    std::string name;
    std::string type;
    std::string description;
};

struct DocumentationDeclaration
{
    std::string kind;
    std::string name;
    std::string qualifiedName;
    std::string signature;
    std::string returnType;
    std::string access;
    std::string description;
    std::string returns;
    std::string remarks;
    std::string warning;
    std::string deprecation;
    std::string author;
    std::string version;
    std::string exception;
    std::vector<DocumentationParameter> parameters;
    std::vector<std::string> examples;
    std::vector<std::string> references;
    std::vector<std::string> invalidTags;
    std::vector<DocumentationDeclaration> children;
    SourceLocation location;
    bool documented = false;
    bool builtin = false;
};

struct DocumentationModel
{
    std::string projectName;
    std::string description;
    std::string version;
    std::vector<DocumentationDeclaration> declarations;
    std::vector<DocumentationDiagnostic> diagnostics;
};

class DocumentationGenerator final
{
public:
    [[nodiscard]] DocumentationModel analyze(const Program& program,
                                               const DocumentationOptions& options) const;
    [[nodiscard]] std::vector<DocumentationDiagnostic> validate(
        const DocumentationModel& model, bool warnUndocumented) const;
    [[nodiscard]] std::vector<std::filesystem::path> generate(
        const DocumentationModel& model, const DocumentationOptions& options) const;
};

[[nodiscard]] std::string renderMarkdown(const DocumentationModel& model);
[[nodiscard]] std::string renderHtml(const DocumentationModel& model,
                                     const DocumentationOptions& options);
} // namespace wobble::docs
