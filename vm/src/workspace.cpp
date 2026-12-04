#include "workspace.hpp"

#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <array>
#include <charconv>
#include <exception>
#include <istream>
#include <new>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace st80 {
namespace {

constexpr std::size_t maximumRequestBytes = 64 * 1024;

struct WorkspaceRequest {
    std::string command;
    std::string payload;
};

std::optional<WorkspaceRequest> readRequest(std::istream& input) {
    std::array<char, 24> header;
    input.getline(header.data(), static_cast<std::streamsize>(header.size()));
    if (input.eof() && input.gcount() == 0) {
        return std::nullopt;
    }
    if (!input || input.eof()) {
        throw std::runtime_error("Incomplete Workspace request header");
    }

    // getline counts the delimiter as well as the bytes it stores.
    const std::string_view line{header.data(), static_cast<std::size_t>(input.gcount() - 1)};
    const auto delimiter = line.find(' ');
    const auto command = delimiter == std::string_view::npos ? "evaluate" : line.substr(0, delimiter);
    const auto size = delimiter == std::string_view::npos ? line : line.substr(delimiter + 1);
    const auto end = size.data() + size.size();
    std::size_t length = 0;
    const auto [parsed, error] = std::from_chars(size.data(), end, length);
    if (error != std::errc{} || parsed != end || length > maximumRequestBytes) {
        throw std::runtime_error("Invalid Workspace payload length");
    }

    std::string payload(length, '\0');
    if (!input.read(payload.data(), static_cast<std::streamsize>(payload.size()))) {
        throw std::runtime_error("Incomplete Workspace payload");
    }
    return WorkspaceRequest{std::string{command}, std::move(payload)};
}

Oop sendUnary(Heap& heap, Oop receiver, Oop selector) {
    constexpr std::array code{
        static_cast<std::byte>(Opcode::pushLiteral), std::byte{0xD1},
        static_cast<std::byte>(Opcode::returnTop),
    };
    // The entry method keeps the receiver alive when the interpreter reaches a GC safepoint.
    return executeMethod(heap, heap.newCompiledMethod({}, std::array{receiver, selector}, code));
}

struct WorkspaceResult {
    bool failed;
    std::string text;
};

std::string workspaceErrorText(std::string_view printed, bool invalidExpression) {
    if (invalidExpression) {
        return printed == "Fehler: Ungültiger Ausdruck" ? "Error: Invalid expression" : std::string{printed};
    }

    // Translate the terminal's standard diagnostics only after identifying a failed evaluation.
    // The rest of the message, including any text supplied by Smalltalk code, is kept as written.
    constexpr std::string_view terminalErrorPrefix = "Fehler: ";
    if (!printed.starts_with(terminalErrorPrefix)) {
        return std::string{printed};
    }
    printed.remove_prefix(terminalErrorPrefix.size());

    constexpr std::array<std::pair<std::string_view, std::string_view>, 4> messages{{
        {"Klassenname muss ein Symbol sein", "Class name must be a Symbol"},
        {"Instanzvariablennamen müssen ein String sein", "Instance variable names must be a String"},
        {"Globaler Name bereits vergeben", "The global name is already in use"},
        {"Quelltext muss ein String sein", "Source code must be a String"},
    }};
    std::string result{"Error: "};
    for (const auto& [german, english] : messages) {
        if (printed == german) {
            return result.append(english);
        }
    }

    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> prefixes{{
        {"Nachricht nicht verstanden: ", "Message not understood: "},
        {"Ungültige Methode: ", "Invalid method: "},
        {"Ungültige Klassendefinition: ", "Invalid class definition: "},
    }};
    for (const auto& [german, english] : prefixes) {
        if (printed.starts_with(german)) {
            return result.append(english).append(printed.substr(german.size()));
        }
    }
    return result.append(printed);
}

WorkspaceResult evaluate(Heap& heap, const BootstrapObjects& objects, Oop errorClass, std::string_view source) {
    const auto text = heap.newString(objects.stringClass, source);
    const auto value = sendUnary(heap, text, objects.evaluateSelector);
    if (value == Oop{}) {
        return {true, "Error: The expression did not return a value"};
    }
    const auto invalidExpression = value == objects.invalidExpression;
    const auto failed = invalidExpression || heap.classOf(value) == errorClass;
    const auto printed = sendUnary(heap, value, objects.printStringSelector);
    if (!heap.isString(printed)) {
        throw std::runtime_error("printString did not return a String");
    }
    const auto result = heap.stringValue(printed);
    return {failed, failed ? workspaceErrorText(result, invalidExpression) : std::string{result}};
}

void appendJsonString(std::string& json, std::string_view value) {
    constexpr std::string_view hex = "0123456789abcdef";
    json += '"';
    for (const auto character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20) {
            json += "\\u00";
            json += hex[byte >> 4];
            json += hex[byte & 0x0F];
        } else {
            if (character == '"' || character == '\\') {
                json += '\\';
            }
            json += character;
        }
    }
    json += '"';
}

std::string classCatalog(const Heap& heap) {
    const auto metaclassClass = heap.findClass("Metaclass").value();
    std::string json{"["};
    for (const auto klass : heap.namedClasses()) {
        if (heap.classOf(klass) == metaclassClass) {
            continue;
        }
        if (json.size() > 1) {
            json += ',';
        }
        json += "{\"name\":";
        appendJsonString(json, heap.className(klass));
        json += ",\"superclass\":";
        if (const auto superclass = heap.superclassOf(klass); superclass != Oop{}) {
            appendJsonString(json, heap.className(superclass));
        } else {
            json += "null";
        }
        json += '}';
    }
    json += ']';
    return json;
}

Oop browserClass(const Heap& heap, std::string_view name) {
    const auto klass = heap.findClass(name);
    if (!klass || heap.findClass("Metaclass") == heap.classOf(*klass)) {
        throw std::invalid_argument("The selected class is not available in this session.");
    }
    return *klass;
}

void appendMethodList(std::string& json, const Heap& heap, Oop klass) {
    json += '[';
    const auto start = json.size();
    for (const auto& [selector, source] : heap.localMethods(klass)) {
        if (json.size() > start) {
            json += ',';
        }
        json += "{\"selector\":";
        appendJsonString(json, selector);
        json += ",\"source\":";
        if (source) {
            appendJsonString(json, *source);
        } else {
            json += "null";
        }
        json += '}';
    }
    json += ']';
}

std::string classMethods(const Heap& heap, std::string_view name) {
    const auto klass = browserClass(heap, name);
    std::string json{"{\"instance\":"};
    appendMethodList(json, heap, klass);
    json += ",\"class\":";
    appendMethodList(json, heap, heap.classOf(klass));
    json += '}';
    return json;
}

WorkspaceResult compileBrowserMethod(Heap& heap, const BootstrapObjects& objects, std::string_view payload) try {
    const auto readField = [&] {
        const auto delimiter = payload.find('\n');
        if (delimiter == std::string_view::npos || delimiter == 0) {
            throw std::invalid_argument("The method compilation request is incomplete.");
        }
        const auto field = payload.substr(0, delimiter);
        payload.remove_prefix(delimiter + 1);
        return field;
    };
    const auto klass = browserClass(heap, readField());
    const auto side = readField();
    const auto selector = readField();
    if (side != "instance" && side != "class") {
        throw std::invalid_argument("Select the instance side or the class side.");
    }
    const auto owner = side == "class" ? heap.classOf(klass) : klass;
    static_cast<void>(loadBootstrapMethod(heap, objects, owner, payload, selector));
    return {false, std::string{payload}};
} catch (const BootstrapSourceError& error) {
    return {true, std::string{"Could not compile method: "} + error.what()};
}

WorkspaceResult processRequest(Heap& heap, const BootstrapObjects& objects, Oop errorClass,
                               const WorkspaceRequest& request) try {
    if (request.command == "evaluate") {
        return evaluate(heap, objects, errorClass, request.payload);
    }
    if (request.command == "classes" && request.payload.empty()) {
        return {false, classCatalog(heap)};
    }
    if (request.command == "methods") {
        return {false, classMethods(heap, request.payload)};
    }
    if (request.command == "compile") {
        return compileBrowserMethod(heap, objects, request.payload);
    }
    return {true, "Invalid Class Browser request."};
} catch (const std::bad_alloc&) {
    throw;
} catch (const std::exception& error) {
    const auto prefix = request.command == "evaluate" ? "Error: " : "";
    return {true, std::string{prefix} + error.what()};
}

} // namespace

void runWorkspace(Heap& heap, const BootstrapObjects& objects, std::istream& input, std::ostream& output) {
    const auto errorClass = heap.findClass("EvaluationError").value();
    while (const auto request = readRequest(input)) {
        const auto result = processRequest(heap, objects, errorClass, *request);
        // A compile request can allocate without entering the interpreter.
        heap.collectIfNeeded();
        output << (result.failed ? "error " : "ok ") << result.text.size() << '\n';
        output.write(result.text.data(), static_cast<std::streamsize>(result.text.size()));
        output.flush();
    }
}

} // namespace st80
