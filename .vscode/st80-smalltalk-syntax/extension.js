const vscode = require("vscode");

const language = "st80-smalltalk";
const legend = new vscode.SemanticTokensLegend(["parameter", "variable"]);
const reservedNames = new Set(["self", "super", "true", "false", "nil"]);
const operandBoundaries = new Set([".", "^", ":=", "(", "["]);
const identifier = /^[A-Za-z][A-Za-z0-9]*$/;
// Keep strings, symbols and comments intact so their contents cannot become variable references.
const tokens = /"[^"]*"?|#?'(?:''|[^'])*'?|\$[\s\S]|#[A-Za-z][A-Za-z0-9:]*|:=|[A-Za-z][A-Za-z0-9]*(?::(?![=]))?|\S/g;

function provideDocumentSemanticTokens(document) {
    const builder = new vscode.SemanticTokensBuilder(legend);
    const source = document.getText();
    const header = /^\s*[A-Za-z][A-Za-z0-9]*:\s*([A-Za-z][A-Za-z0-9]*)\b/.exec(source);
    if (!header || reservedNames.has(header[1])) {
        return builder.build();
    }

    const [signature, parameter] = header;
    const variables = new Map([[parameter, "parameter"]]);
    const addVariable = (name, offset) => {
        const start = document.positionAt(offset);
        const end = document.positionAt(offset + name.length);
        builder.push(new vscode.Range(start, end), variables.get(name));
    };
    addVariable(parameter, signature.length - parameter.length);

    // Bootstrap methods have one argument and may open with a temporary declaration.
    const body = source.slice(signature.length);
    const declaration = /^\s*\|[^|]*(?:\||$)/.exec(body)?.[0] ?? "";
    for (const match of declaration.matchAll(tokens)) {
        const name = match[0];
        if (identifier.test(name) && !reservedNames.has(name) && !variables.has(name)) {
            variables.set(name, "variable");
            addVariable(name, signature.length + match.index);
        }
    }

    const bodyStart = signature.length + declaration.length;
    let expectsOperand = true;
    for (const match of source.slice(bodyStart).matchAll(tokens)) {
        const token = match[0];
        if (token.startsWith('"')) {
            continue;
        }
        if (expectsOperand && variables.has(token)) {
            addVariable(token, bodyStart + match.index);
        }
        // After an operand, a unary selector can have the same spelling as a variable.
        expectsOperand = operandBoundaries.has(token) || (token.endsWith(":") && !token.startsWith("#"));
    }

    return builder.build();
}

function activate(context) {
    const provider = { provideDocumentSemanticTokens };
    context.subscriptions.push(vscode.languages.registerDocumentSemanticTokensProvider(language, provider, legend));
}

module.exports = { activate };
