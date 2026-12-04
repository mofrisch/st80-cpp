#include "bootstrap.hpp"
#include "KernelMethods.hpp"
#include "bootstrap_compiler.hpp"

#include <algorithm>
#include <string>

namespace st80 {

BootstrapObjects bootstrap(Heap& heap) {
    if (!heap.specialObjects_) {
        constexpr std::string_view requiredClasses[]{
            "Object", "Magnitude", "Boolean", "SmallInteger", "UndefinedObject", "True", "False", "String",
            "TerminalInput", "TerminalOutput", "InvalidExpression", "ByteWriteBuffer", "Symbol", "CompiledMethod",
            "Character", "Array", "Message", "EvaluationError", "SystemDictionary", "Association",
        };
        loadBootstrapClasses(heap, kernelHierarchy, requiredClasses);
        const auto smallIntegerClass = heap.findClass("SmallInteger").value();
        const auto characterClass = heap.findClass("Character").value();
        std::array<Oop, 256> characters{};
        for (std::size_t code = 0; code < characters.size(); ++code) {
            const auto character = heap.newInstance(characterClass, 1);
            heap.fields(character).front() = heap.newSmallInteger(smallIntegerClass, static_cast<std::int64_t>(code));
            characters[code] = character;
        }
        heap.specialObjects_ = Heap::SpecialObjects{
            .smallIntegerClass = smallIntegerClass,
            .nilObject = heap.newInstance(heap.findClass("UndefinedObject").value(), 0),
            .trueObject = heap.newBoolean(heap.findClass("True").value(), true),
            .falseObject = heap.newBoolean(heap.findClass("False").value(), false),
            .invalidExpression = heap.newInstance(heap.findClass("InvalidExpression").value(), 0),
            .systemDictionary = {},
            .smallIntegerConstants = {
                heap.newSmallInteger(smallIntegerClass, -1), heap.newSmallInteger(smallIntegerClass, 0),
                heap.newSmallInteger(smallIntegerClass, 1), heap.newSmallInteger(smallIntegerClass, 2),
            },
            .characters = characters,
        };

        const auto isClassGlobal = [](const auto& entry) {
            return !entry.first.ends_with(" class") && entry.first != "Smalltalk";
        };
        const auto bindingCount = static_cast<std::size_t>(
            std::ranges::count_if(heap.namedClasses_, isClassGlobal)) + 1;
        const auto systemClass = heap.findClass("SystemDictionary").value();
        const auto system = heap.instantiate(systemClass, bindingCount).value();
        const auto associationClass = heap.findClass("Association").value();
        auto entry = heap.storagePointers(heap.block(system), false).begin();
        const auto bind = [&](std::string_view name, Oop value) {
            const auto association = heap.instantiate(associationClass).value();
            const auto fields = heap.fields(association);
            fields[0] = heap.internSymbol(name);
            fields[1] = value;
            *entry++ = association;
        };
        // Seed the packed Dictionary before compiling methods that reference these bindings.
        bind("Smalltalk", system);
        for (const auto& klass : heap.namedClasses_) {
            if (isClassGlobal(klass)) {
                bind(klass.first, klass.second);
            }
        }
        heap.fields(system).front() = heap.newSmallIntegerFromSize(bindingCount);
        heap.specialObjects_->systemDictionary = system;
    }
    const auto& special = *heap.specialObjects_;

    const BootstrapObjects objects{
        .classClass = heap.findClass("Class").value(),
        .objectClass = heap.findClass("Object").value(),
        .magnitudeClass = heap.findClass("Magnitude").value(),
        .booleanClass = heap.findClass("Boolean").value(),
        .smallIntegerClass = special.smallIntegerClass,
        .classSelector = heap.internSymbol("class"),
        .classNameSelector = heap.internSymbol("name"),
        .superclassSelector = heap.internSymbol("superclass"),
        .notSelector = heap.internSymbol("not"),
        .isNilSelector = heap.internSymbol("isNil"),
        .notNilSelector = heap.internSymbol("notNil"),
        .asciiValueSelector = heap.internSymbol("asciiValue"),
        .asStringSelector = heap.internSymbol("asString"),
        .instVarAtSelector = heap.internSymbol("instVarAt:"),
        .isMemberOfSelector = heap.internSymbol("isMemberOf:"),
        .isKindOfSelector = heap.internSymbol("isKindOf:"),
        .inheritsFromSelector = heap.internSymbol("inheritsFrom:"),
        .yourselfSelector = heap.internSymbol("yourself"),
        .additionSelector = heap.internSymbol("+"),
        .subtractionSelector = heap.internSymbol("-"),
        .multiplicationSelector = heap.internSymbol("*"),
        .nilObject = special.nilObject,
        .trueObject = special.trueObject,
        .falseObject = special.falseObject,
        .standardInput = heap.newInstance(heap.findClass("TerminalInput").value(), 0),
        .nextByteSelector = heap.internSymbol("nextByte"),
        .stringClass = heap.findClass("String").value(),
        .byteAtSelector = heap.internSymbol("byteAt:"),
        .stringAtSelector = heap.internSymbol("at:"),
        .identitySelector = heap.internSymbol("=="),
        .equalitySelector = heap.internSymbol("="),
        .lessThanSelector = heap.internSymbol("<"),
        .greaterThanSelector = heap.internSymbol(">"),
        .lessThanOrEqualSelector = heap.internSymbol("<="),
        .greaterThanOrEqualSelector = heap.internSymbol(">="),
        .notEqualSelector = heap.internSymbol("~="),
        .floorDivideSelector = heap.internSymbol("//"),
        .moduloSelector = heap.internSymbol("\\\\"),
        .quotientSelector = heap.internSymbol("quo:"),
        .conjunctionSelector = heap.internSymbol("&"),
        .disjunctionSelector = heap.internSymbol("|"),
        .byteWriteBufferClass = heap.findClass("ByteWriteBuffer").value(),
        .nextPutByteSelector = heap.internSymbol("nextPutByte:"),
        .nextPutQuotedByteSelector = heap.internSymbol("nextPutQuotedByte:"),
        .contentsSelector = heap.internSymbol("contents"),
        .standardOutput = heap.newInstance(heap.findClass("TerminalOutput").value(), 0),
        .sizeSelector = heap.internSymbol("size"),
        .newSelector = heap.internSymbol("new"),
        .printDigitOnSelector = heap.internSymbol("printDigitOn:"),
        .printOnSelector = heap.internSymbol("printOn:"),
        .printNegativeOnSelector = heap.internSymbol("printNegativeOn:"),
        .readLineFromSelector = heap.internSymbol("readLineFrom:"),
        .evaluateSelector = heap.internSymbol("evaluate"),
        .invalidExpression = special.invalidExpression,
        .printStringSelector = heap.internSymbol("printString"),
        .writeStringSelector = heap.internSymbol("writeString:"),
        .printResultOfSelector = heap.internSymbol("printResultOf:"),
    };
    for (const auto source : kernelMethods) {
        declareQualifiedBootstrapMethod(heap, source);
    }
    for (const auto source : kernelMethods) {
        try {
            static_cast<void>(loadQualifiedBootstrapMethod(heap, objects, source));
        } catch (const std::runtime_error& error) {
            throw std::runtime_error(std::string(source.substr(0, source.find('\n'))) + "\n" + error.what());
        }
    }

    return objects;
}

} // namespace st80
