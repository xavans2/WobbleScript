#include "BytecodeWriter.hpp"

#include <bit>
#include <fstream>
#include <limits>
#include <ostream>

namespace wobble
{
namespace
{
void writeU8(std::ostream& out, const std::uint8_t value) { out.put(static_cast<char>(value)); }
void writeU16(std::ostream& out, const std::uint16_t value)
{
    writeU8(out, static_cast<std::uint8_t>(value));
    writeU8(out, static_cast<std::uint8_t>(value >> 8U));
}
void writeU32(std::ostream& out, const std::uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        writeU8(out, static_cast<std::uint8_t>(value >> shift));
}
void writeU64(std::ostream& out, const std::uint64_t value)
{
    for (unsigned shift = 0; shift < 64; shift += 8)
        writeU8(out, static_cast<std::uint8_t>(value >> shift));
}
void writeString(std::ostream& out, const std::string& value)
{
    if (value.size() > std::numeric_limits<std::uint32_t>::max())
        throw BytecodeError("String is too large for the WBC format.");
    writeU32(out, static_cast<std::uint32_t>(value.size()));
    out.write(value.data(), static_cast<std::streamsize>(value.size()));
}
void requireGood(const std::ostream& out)
{
    if (!out) throw BytecodeError("Failed while writing WBC data.");
}
void checkStringId(const Bytecode& code, const std::uint32_t id)
{
    if (id >= code.stringTable.size()) throw BytecodeError("Invalid string table reference.");
}
} // namespace

void BytecodeWriter::write(const Bytecode& code, std::ostream& out)
{
    if (code.version < WbcMinimumReadableVersion || code.version > WbcFormatVersion)
        throw BytecodeError("Unsupported WBC version.");
    out.write("WBC\0", 4);
    writeU16(out, code.version);
    writeU16(out, code.mmEnabled ? 1U : 0U); // bit 0 enables optional Mm runtime support

    if (code.stringTable.size() > UINT32_MAX || code.constants.size() > UINT32_MAX ||
        code.globals.size() > UINT32_MAX || code.classes.size() > UINT32_MAX ||
        code.functions.size() > UINT32_MAX || code.instructions.size() > UINT32_MAX)
        throw BytecodeError("WBC section exceeds the format limits.");

    writeU32(out, static_cast<std::uint32_t>(code.stringTable.size()));
    for (const std::string& value : code.stringTable) writeString(out, value);

    writeU32(out, static_cast<std::uint32_t>(code.constants.size()));
    for (const BytecodeConstant& constant : code.constants)
    {
        writeU8(out, static_cast<std::uint8_t>(constant.kind));
        switch (constant.kind)
        {
        case ConstantKind::Integer:
            writeU64(out, static_cast<std::uint64_t>(std::get<std::int64_t>(constant.value)));
            break;
        case ConstantKind::Float:
            writeU32(out, std::bit_cast<std::uint32_t>(std::get<float>(constant.value)));
            break;
        case ConstantKind::Double:
            writeU64(out, std::bit_cast<std::uint64_t>(std::get<double>(constant.value)));
            break;
        case ConstantKind::Boolean:
            writeU8(out, std::get<bool>(constant.value) ? 1 : 0);
            break;
        case ConstantKind::String: case ConstantKind::Character:
            checkStringId(code, std::get<std::uint32_t>(constant.value));
            writeU32(out, std::get<std::uint32_t>(constant.value));
            break;
        case ConstantKind::Null: break;
        default: throw BytecodeError("Invalid WBC constant tag.");
        }
    }

    writeU32(out, static_cast<std::uint32_t>(code.globals.size()));
    for (const GlobalMetadata& global : code.globals)
    {
        checkStringId(code, global.name); checkStringId(code, global.qualifiedName);
        checkStringId(code, global.type);
        writeU32(out, global.name); writeU32(out, global.qualifiedName);
        writeU32(out, global.type); writeU32(out, global.slot);
    }

    writeU32(out, static_cast<std::uint32_t>(code.classes.size()));
    for (const ClassMetadata& cls : code.classes)
    {
        checkStringId(code, cls.name); checkStringId(code, cls.qualifiedName);
        writeU32(out, cls.id); writeU32(out, cls.name); writeU32(out, cls.qualifiedName);
        if (cls.fields.size() > UINT32_MAX) throw BytecodeError("Too many class fields.");
        writeU32(out, static_cast<std::uint32_t>(cls.fields.size()));
        for (const FieldMetadata& field : cls.fields)
        {
            checkStringId(code, field.name); checkStringId(code, field.type);
            writeU32(out, field.name); writeU32(out, field.type); writeU32(out, field.index);
        }
    }

    writeU32(out, static_cast<std::uint32_t>(code.functions.size()));
    for (const FunctionMetadata& fn : code.functions)
    {
        checkStringId(code, fn.name); checkStringId(code, fn.qualifiedName);
        checkStringId(code, fn.nameSpace); checkStringId(code, fn.className);
        checkStringId(code, fn.returnType);
        if (fn.parameterNames.size() != fn.parameterCount ||
            fn.parameterTypes.size() != fn.parameterCount)
            throw BytecodeError("Function parameter metadata is inconsistent.");
        writeU32(out, fn.id); writeU32(out, fn.name); writeU32(out, fn.qualifiedName);
        writeU32(out, fn.nameSpace); writeU32(out, fn.className); writeU32(out, fn.returnType);
        writeU32(out, fn.startInstruction); writeU32(out, fn.instructionCount);
        writeU16(out, fn.parameterCount); writeU16(out, fn.localCount);
        const std::uint8_t flags = static_cast<std::uint8_t>((fn.isNative ? 1U : 0U) |
            (fn.hasReceiver ? 2U : 0U) | (fn.variadic ? 4U : 0U));
        writeU8(out, flags);
        for (std::size_t i = 0; i < fn.parameterNames.size(); ++i)
        {
            checkStringId(code, fn.parameterNames[i]); checkStringId(code, fn.parameterTypes[i]);
            writeU32(out, fn.parameterNames[i]); writeU32(out, fn.parameterTypes[i]);
        }
    }
    writeU32(out, code.entryFunctionId);

    writeU32(out, static_cast<std::uint32_t>(code.instructions.size()));
    for (const Instruction& instruction : code.instructions)
    {
        if (!isValidOpcode(static_cast<std::uint8_t>(instruction.opcode)))
            throw BytecodeError("Invalid opcode in bytecode stream.");
        checkStringId(code, instruction.sourceFile);
        if (instruction.operands.size() > UINT8_MAX) throw BytecodeError("Too many operands.");
        writeU8(out, static_cast<std::uint8_t>(instruction.opcode));
        writeU8(out, static_cast<std::uint8_t>(instruction.operands.size()));
        for (const std::int64_t operand : instruction.operands)
            writeU64(out, static_cast<std::uint64_t>(operand));
        writeU32(out, instruction.line); writeU32(out, instruction.column);
        writeU32(out, instruction.sourceFile);
    }
    if (code.version >= 2)
    {
        writeU8(out, code.debugInfoEnabled ? 1U : 0U);
        if (code.debugInfoEnabled)
        {
            if (code.debugModules.size() > UINT32_MAX) throw BytecodeError("Too many debug modules.");
            writeU32(out, static_cast<std::uint32_t>(code.debugModules.size()));
            for (const auto& module : code.debugModules)
            {
                checkStringId(code, module.name); checkStringId(code, module.nameSpace);
                if (module.sourceFile != NoDebugString) checkStringId(code, module.sourceFile);
                writeU32(out, module.name); writeU32(out, module.nameSpace); writeU32(out, module.sourceFile);
            }
            writeU32(out, static_cast<std::uint32_t>(code.globals.size()));
            for (std::size_t i = 0; i < code.globals.size(); ++i)
            {
                const auto file = i < code.globalSourceFiles.size() ? code.globalSourceFiles[i] : NoDebugString;
                const auto line = i < code.globalSourceLines.size() ? code.globalSourceLines[i] : 0;
                const auto column = i < code.globalSourceColumns.size() ? code.globalSourceColumns[i] : 0;
                if (file != NoDebugString) checkStringId(code, file);
                writeU32(out, file); writeU32(out, line); writeU32(out, column);
            }
            writeU32(out, static_cast<std::uint32_t>(code.functions.size()));
            for (std::size_t i = 0; i < code.functions.size(); ++i)
            {
                const auto file = i < code.functionSourceFiles.size() ? code.functionSourceFiles[i] : NoDebugString;
                const auto line = i < code.functionSourceLines.size() ? code.functionSourceLines[i] : 0;
                const auto column = i < code.functionSourceColumns.size() ? code.functionSourceColumns[i] : 0;
                if (file != NoDebugString) checkStringId(code, file);
                writeU32(out, file); writeU32(out, line); writeU32(out, column);
                const auto* variables = i < code.functionVariables.size() ? &code.functionVariables[i] : nullptr;
                const auto count = variables ? variables->size() : 0;
                if (count > UINT32_MAX) throw BytecodeError("Too many debug variables.");
                writeU32(out, static_cast<std::uint32_t>(count));
                if (!variables) continue;
                for (const auto& variable : *variables)
                {
                    checkStringId(code, variable.name); checkStringId(code, variable.type);
                    if (variable.sourceFile != NoDebugString) checkStringId(code, variable.sourceFile);
                    writeU32(out, variable.name); writeU32(out, variable.type); writeU32(out, variable.slot);
                    writeU32(out, variable.scopeStartInstruction); writeU32(out, variable.scopeEndInstruction);
                    writeU32(out, variable.sourceFile); writeU32(out, variable.declarationLine);
                    writeU32(out, variable.declarationColumn); writeU32(out, variable.scopeId);
                    writeU8(out, static_cast<std::uint8_t>((variable.isParameter ? 1U : 0U) |
                        (variable.isReceiver ? 2U : 0U)));
                }
            }
        }
    }
    requireGood(out);
}

void BytecodeWriter::writeFile(const Bytecode& code, const std::filesystem::path& path)
{
    std::ofstream output(path, std::ios::binary);
    if (!output) throw BytecodeError("Could not create WBC file: " + path.string());
    write(code, output);
}
} // namespace wobble
