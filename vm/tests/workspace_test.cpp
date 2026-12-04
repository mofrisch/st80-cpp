#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "test_runner.hpp"
#include "workspace.hpp"

#include <array>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::Oop;

std::string frame(std::string_view prefix, std::string_view payload) {
    std::string result{prefix};
    if (!prefix.empty()) {
        result += ' ';
    }
    return result + std::to_string(payload.size()) + '\n' + std::string{payload};
}

std::string run(Heap& heap, const st80::BootstrapObjects& objects, const std::string& requests) {
    std::istringstream input{requests};
    std::ostringstream output;
    st80::runWorkspace(heap, objects, input, output);
    return output.str();
}

void expectOutput(Heap& heap, const st80::BootstrapObjects& objects,
                  const std::string& requests, const std::string& expected) {
    const auto output = run(heap, objects, requests);
    if (output != expected) {
        throw std::runtime_error("Unexpected Workspace response: " + output);
    }
}

void keepsMultilineUtf8AndMaximumSizedRequestsFramed() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::string_view utf8 = "'Grüße\nSmalltalk'";
    std::string largestSource{"1 + 2"};
    largestSource.resize(64 * 1024, ' ');
    expectOutput(heap, objects, frame("", largestSource) + frame("", utf8),
                 frame("ok", "3") + frame("ok", utf8));
}

void rejectsMalformedTransportWithoutWritingAResponse() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array cases{
        std::pair{"compile", "Incomplete Workspace request header"},
        std::pair{"unrecognizedCommandNameThatExceedsTheHeaderLimit 0\n", "Incomplete Workspace request header"},
        std::pair{"compile invalid\n", "Invalid Workspace payload length"},
        std::pair{"compile 4x\n", "Invalid Workspace payload length"},
        std::pair{"compile 65537\n", "Invalid Workspace payload length"},
        std::pair{"compile 2\na", "Incomplete Workspace payload"},
    };
    for (const auto& [request, expectedError] : cases) {
        std::istringstream input{request};
        std::ostringstream output;
        try {
            st80::runWorkspace(heap, objects, input, output);
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expectedError && output.str().empty()) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Malformed Workspace request was accepted");
    }
}

void recoversFromEvaluationAndPrintingErrors() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    std::ifstream source{ST80_INVALID_EXPRESSION_PRINT_SOURCE_PATH, std::ios::binary};
    if (!source) {
        throw std::runtime_error("Cannot open InvalidExpression printString source");
    }
    const std::string method{std::istreambuf_iterator<char>{source}, std::istreambuf_iterator<char>{}};
    static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, method));

    expectOutput(heap, objects, frame("", "1 +") + frame("", "42 missingSelector: 1") +
                     frame("", "SmallInteger compile: 'printString ^nil'") +
                     frame("", "1 + 2") + frame("", "'still running'"),
                 frame("error", "Fehler: Ungültiger Ausdruck") +
                     frame("error", "Fehler: Nachricht nicht verstanden: missingSelector:") +
                     frame("ok", "printString") +
                     frame("error", "Fehler: printString did not return a String") +
                     frame("ok", "'still running'"));
}

void reportsAnEmptyEvaluationHandleAsAnError() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array code{static_cast<std::byte>(st80::Opcode::pushLiteral),
                              static_cast<std::byte>(st80::Opcode::returnTop)};
    const auto method = heap.newCompiledMethod({}, std::array{Oop{}}, code);
    heap.installMethod(objects.stringClass, objects.evaluateSelector, method);

    expectOutput(heap, objects, frame("", "1"), frame("error", "Fehler: Der Ausdruck hat keinen Wert geliefert"));
}

void browsesAndCompilesMethodsWithAndWithoutSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto klass = st80::defineBootstrapSubclass(heap, objects.objectClass, "WorkspaceSample", "");
    constexpr std::array code{static_cast<std::byte>(st80::Opcode::returnReceiver)};
    const auto method = heap.newCompiledMethod({}, {}, code);
    heap.installMethod(klass, heap.internSymbol("raw"), method);
    heap.installMethod(heap.classOf(klass), heap.internSymbol("answer"), method);
    static_cast<void>(st80::loadBootstrapMethod(heap, objects, klass, "note ^'ready'"));
    const auto source = R"(answer "Grüße aus C:\tmp"
    ^42)";
    const auto request = std::string{"WorkspaceSample\nclass\nanswer\n"} + source;
    constexpr std::string_view originalMethods =
        R"({"instance":[{"selector":"note","source":"note ^'ready'"},{"selector":"raw","source":null}],)"
        R"("class":[{"selector":"answer","source":null}]})";
    constexpr std::string_view updatedMethods =
        R"({"instance":[{"selector":"note","source":"note ^'ready'"},{"selector":"raw","source":null}],)"
        R"("class":[{"selector":"answer","source":"answer \"Grüße aus C:\\tmp\"\u000a    ^42"}]})";
    heap.setCollectionThreshold(1);

    const auto catalog = run(heap, objects, frame("classes", ""));
    if (catalog.find(R"({"name":"WorkspaceSample","superclass":"Object"})") == std::string::npos ||
        catalog.find(R"("name":"WorkspaceSample class")") != std::string::npos) {
        throw std::runtime_error("Workspace catalog must include the class and its superclass");
    }
    expectOutput(heap, objects, frame("compile", "WorkspaceSample\nclass\nanswer\nanswer ^") +
                     frame("compile", "WorkspaceSample\nclass\nanswer\nrenamed ^1") +
                     frame("compile", "WorkspaceSample\ninstance\nyourself\nyourself ^self") +
                     frame("methods", "WorkspaceSample"),
                 frame("error", "Fehler: Ungültige Methode: Invalid bootstrap method") +
                     frame("error", "Fehler: Ungültige Methode: Der Selektor der ausgewählten Methode muss gleich bleiben.") +
                     frame("error", "Fehler: Ungültige Methode: Die ausgewählte Methode ist auf dieser Seite nicht definiert.") +
                     frame("ok", originalMethods));

    const auto beforeCompile = heap.collectionCount();
    expectOutput(heap, objects, frame("methods", "WorkspaceSample") + frame("compile", request) +
                     frame("methods", "WorkspaceSample"),
                 frame("ok", originalMethods) + frame("ok", source) + frame("ok", updatedMethods));
    if (heap.collectionCount() <= beforeCompile) {
        throw std::runtime_error("Compiling through the Class Browser must reach a GC safepoint");
    }
    expectOutput(heap, objects, frame("", "WorkspaceSample answer"), frame("ok", "42"));
}

void recoversFromInvalidBrowserRequests() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    expectOutput(heap, objects, frame("classes", "unexpected") + frame("methods", "Object class") +
                     frame("methods", "Missing") + frame("compile", "Object\nyourself") +
                     frame("compile", "Object\n\nyourself\nyourself ^self") +
                     frame("compile", "Object\nboth\nyourself\nyourself ^self") + frame("", "3 + 4"),
                 frame("error", "Fehler: Ungültige Workspace-Anfrage.") +
                     frame("error", "Fehler: Die ausgewählte Klasse ist in dieser Sitzung nicht vorhanden.") +
                     frame("error", "Fehler: Die ausgewählte Klasse ist in dieser Sitzung nicht vorhanden.") +
                     frame("error", "Fehler: Die Anfrage zum Übersetzen der Methode ist unvollständig.") +
                     frame("error", "Fehler: Die Anfrage zum Übersetzen der Methode ist unvollständig.") +
                     frame("error", "Fehler: Die Anfrage muss die Instanzseite oder die Klassenseite wählen.") +
                     frame("ok", "7"));
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"keepsMultilineUtf8AndMaximumSizedRequestsFramed", keepsMultilineUtf8AndMaximumSizedRequestsFramed},
        TestCase{"rejectsMalformedTransportWithoutWritingAResponse", rejectsMalformedTransportWithoutWritingAResponse},
        TestCase{"recoversFromEvaluationAndPrintingErrors", recoversFromEvaluationAndPrintingErrors},
        TestCase{"reportsAnEmptyEvaluationHandleAsAnError", reportsAnEmptyEvaluationHandleAsAnError},
        TestCase{"browsesAndCompilesMethodsWithAndWithoutSource", browsesAndCompilesMethodsWithAndWithoutSource},
        TestCase{"recoversFromInvalidBrowserRequests", recoversFromInvalidBrowserRequests},
    };
    return st80::test::runTests(argc, argv, cases);
}
