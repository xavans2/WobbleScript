#include "Diagnostic.hpp"

#include <cstdlib>
#include <iostream>
#include <string_view>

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

void writeDiagnosticJson(std::ostream& output,const DiagnosticSeverity severity,
                         const Diagnostic& diagnostic)
{
    const auto writeString=[&output](const std::string_view value)
    {
        output.put('"');
        for(const unsigned char character:value)
        {
            switch(character)
            {
            case '"':output<<"\\\"";break;case '\\':output<<"\\\\";break;
            case '\n':output<<"\\n";break;case '\r':output<<"\\r";break;case '\t':output<<"\\t";break;
            default:if(character<0x20)output<<"\\u00"<<"0123456789abcdef"[character>>4U]<<"0123456789abcdef"[character&0x0fU];
                   else output.put(static_cast<char>(character));
            }
        }
        output.put('"');
    };
    output<<"{\"severity\":\""<<(severity==DiagnosticSeverity::Error?"error":"warning")<<"\",\"file\":";
    writeString(diagnostic.location.filename);
    output<<",\"line\":"<<diagnostic.location.line<<",\"column\":"<<diagnostic.location.column<<",\"message\":";
    writeString(diagnostic.description);
    output<<",\"code\":";writeString(diagnostic.code);output<<"}\n";
}
} // namespace wobble
