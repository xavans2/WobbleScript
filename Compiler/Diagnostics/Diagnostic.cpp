#include "Diagnostic.hpp"

#include <cstdlib>
#include <iostream>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace wobble
{
namespace
{
bool colorEnabled(const std::ostream& output)
{
    if(std::getenv("NO_COLOR")!=nullptr)return false;
#ifdef _WIN32
    return &output==&std::cerr&&_isatty(_fileno(stderr))!=0;
#else
    return &output==&std::cerr&&isatty(STDERR_FILENO)!=0;
#endif
}
}

void writeDiagnostic(std::ostream& output,const DiagnosticSeverity severity,
                     const std::string& code,const std::string& description,
                     const SourceLocation& location)
{
    const bool colored=colorEnabled(output);
    const char* severityColor=severity==DiagnosticSeverity::Error?"\033[1;31m":"\033[1;33m";
    const char* reset="\033[0m";
    const char* label=severity==DiagnosticSeverity::Error?"Error":"Warning";
    if(colored)output<<severityColor;
    output<<label;
    if(colored)output<<reset;
    if(!code.empty())output<<" ["<<code<<']';
    if(!location.filename.empty())
    {
        output<<" in ";if(colored)output<<"\033[1;36m";
        output<<location.filename;if(colored)output<<reset;
        output<<'\n';
        if(colored)output<<"\033[1;36m";
        output<<"Line "<<location.line<<", Column "<<location.column;
        if(colored)output<<reset;
    }
    output<<'\n';
    if(colored)output<<severityColor;
    output<<description;
    if(colored)output<<reset;
    output<<'\n';
}

void writeDiagnostic(std::ostream& output,const DiagnosticSeverity severity,
                     const Diagnostic& diagnostic)
{
    writeDiagnostic(output,severity,diagnostic.code,diagnostic.description,diagnostic.location);
}
} // namespace wobble
