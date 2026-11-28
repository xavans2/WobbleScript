#pragma once
#include "Bytecode.hpp"
#include <iosfwd>
namespace wobble { class Disassembler final { public: static void write(const Bytecode&, std::ostream&); }; }
