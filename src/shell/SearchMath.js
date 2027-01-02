// Pure-JavaScript calculator and unit converter for Spotlight Search.
// Uses a recursive-descent parser (never eval/Function).

.pragma library

var UNIT_DEFS = {
    // Length (base: metre)
    mm:      { cat: "len", factor: 0.001, label: "mm" },
    cm:      { cat: "len", factor: 0.01, label: "cm" },
    m:       { cat: "len", factor: 1, label: "m" },
    km:      { cat: "len", factor: 1000, label: "km" },
    in:      { cat: "len", factor: 0.0254, label: "in" },
    inch:    { cat: "len", factor: 0.0254, label: "in" },
    inches:  { cat: "len", factor: 0.0254, label: "in" },
    ft:      { cat: "len", factor: 0.3048, label: "ft" },
    foot:    { cat: "len", factor: 0.3048, label: "ft" },
    feet:    { cat: "len", factor: 0.3048, label: "ft" },
    yd:      { cat: "len", factor: 0.9144, label: "yd" },
    mi:      { cat: "len", factor: 1609.344, label: "mi" },
    mile:    { cat: "len", factor: 1609.344, label: "mi" },
    miles:   { cat: "len", factor: 1609.344, label: "mi" },

    // Mass (base: kilogram)
    mg:      { cat: "mass", factor: 0.000001, label: "mg" },
    g:       { cat: "mass", factor: 0.001, label: "g" },
    kg:      { cat: "mass", factor: 1, label: "kg" },
    oz:      { cat: "mass", factor: 0.028349523125, label: "oz" },
    lb:      { cat: "mass", factor: 0.45359237, label: "lb" },
    lbs:     { cat: "mass", factor: 0.45359237, label: "lb" },

    // Data (base: byte)
    b:       { cat: "data", factor: 1, label: "B" },
    kb:      { cat: "data", factor: 1e3, label: "KB" },
    mb:      { cat: "data", factor: 1e6, label: "MB" },
    gb:      { cat: "data", factor: 1e9, label: "GB" },
    tb:      { cat: "data", factor: 1e12, label: "TB" },
    kib:     { cat: "data", factor: 1024, label: "KiB" },
    mib:     { cat: "data", factor: 1024 * 1024, label: "MiB" },
    gib:     { cat: "data", factor: 1024 * 1024 * 1024, label: "GiB" },
    tib:     { cat: "data", factor: 1024 * 1024 * 1024 * 1024, label: "TiB" },

    // Volume (base: litre)
    ml:      { cat: "vol", factor: 0.001, label: "mL" },
    l:       { cat: "vol", factor: 1, label: "L" },
    cup:     { cat: "vol", factor: 0.2365882365, label: "cup" },
    cups:    { cat: "vol", factor: 0.2365882365, label: "cup" },
    pt:      { cat: "vol", factor: 0.473176473, label: "pt" },
    gal:     { cat: "vol", factor: 3.785411784, label: "gal" },

    // Time (base: second)
    ms:      { cat: "time", factor: 0.001, label: "ms" },
    s:       { cat: "time", factor: 1, label: "s" },
    sec:     { cat: "time", factor: 1, label: "s" },
    min:     { cat: "time", factor: 60, label: "min" },
    h:       { cat: "time", factor: 3600, label: "h" },
    hr:      { cat: "time", factor: 3600, label: "h" },
    d:       { cat: "time", factor: 86400, label: "d" },
    day:     { cat: "time", factor: 86400, label: "d" },
    days:    { cat: "time", factor: 86400, label: "d" },

    // Speed (base: m/s)
    "m/s":   { cat: "speed", factor: 1, label: "m/s" },
    "km/h":  { cat: "speed", factor: 1 / 3.6, label: "km/h" },
    kph:     { cat: "speed", factor: 1 / 3.6, label: "km/h" },
    mph:     { cat: "speed", factor: 0.44704, label: "mph" },
    kn:      { cat: "speed", factor: 0.514444, label: "kn" },
    knot:    { cat: "speed", factor: 0.514444, label: "kn" },
    knots:   { cat: "speed", factor: 0.514444, label: "kn" },

    // Area (base: m^2)
    sqm:     { cat: "area", factor: 1, label: "m²" },
    m2:      { cat: "area", factor: 1, label: "m²" },
    km2:     { cat: "area", factor: 1e6, label: "km²" },
    sqft:    { cat: "area", factor: 0.09290304, label: "ft²" },
    ft2:     { cat: "area", factor: 0.09290304, label: "ft²" },
    acre:    { cat: "area", factor: 4046.8564224, label: "acre" },
    acres:   { cat: "area", factor: 4046.8564224, label: "acres" },
    ha:      { cat: "area", factor: 10000, label: "ha" },
    hectare: { cat: "area", factor: 10000, label: "ha" },

    // Energy (base: joule)
    j:       { cat: "energy", factor: 1, label: "J" },
    kj:      { cat: "energy", factor: 1000, label: "kJ" },
    cal:     { cat: "energy", factor: 4.184, label: "cal" },
    kcal:    { cat: "energy", factor: 4184, label: "kcal" },
    wh:      { cat: "energy", factor: 3600, label: "Wh" },
    kwh:     { cat: "energy", factor: 3.6e6, label: "kWh" }
}

// Offline approximate currency rates relative to 1 USD.
var CURRENCY_USD = {
    usd: 1.0, "$": 1.0,
    eur: 0.92, "€": 0.92,
    gbp: 0.79, "£": 0.79,
    nzd: 1.66,
    aud: 1.52,
    cad: 1.38,
    jpy: 152.0,
    chf: 0.88,
    cny: 7.22,
    inr: 84.0
}

function tryCurrencyConversion(text) {
    var match = /^\s*([$€£])?\s*(\d+(?:\.\d+)?)\s*([a-zA-Z]{3})?\s+(?:to|in)\s+([a-zA-Z]{3})\s*$/i.exec(text)
    if (!match) {
        return null
    }
    var fromKey = (match[3] || match[1] || "").toLowerCase()
    var toKey = match[4].toLowerCase()
    if (!CURRENCY_USD[fromKey] || !CURRENCY_USD[toKey]) {
        return null
    }
    var labelMap = { "$": "USD", "€": "EUR", "£": "GBP" }
    var fromLabel = (labelMap[fromKey] || fromKey).toUpperCase()
    var toLabel = toKey.toUpperCase()
    var amount = parseFloat(match[2])
    var converted = amount / CURRENCY_USD[fromKey] * CURRENCY_USD[toKey]
    var formatted = formatNumber(converted, toLabel === "JPY" ? 0 : 2)
    if (formatted === null) {
        return null
    }
    return {
        expression: match[2] + " " + fromLabel + " to " + toLabel,
        result: formatted,
        display: match[2] + " " + fromLabel + " ≈ " + formatted + " " + toLabel + " (est.)"
    }
}

function tryBaseConversion(text) {
    var match = /^\s*(0x[0-9a-f]+|0b[01]+|\d+)\s+(?:to|in)\s+(hex|bin|dec)\s*$/i.exec(text)
    if (!match) {
        return null
    }
    var raw = match[1].toLowerCase()
    var target = match[2].toLowerCase()
    var num = raw.indexOf("0x") === 0 ? parseInt(raw.slice(2), 16)
        : (raw.indexOf("0b") === 0 ? parseInt(raw.slice(2), 2) : parseInt(raw, 10))
    if (!isFinite(num) || isNaN(num)) {
        return null
    }
    var out = target === "hex" ? ("0x" + num.toString(16).toUpperCase())
        : (target === "bin" ? ("0b" + num.toString(2)) : String(num))
    return {
        expression: match[1] + " to " + target,
        result: out,
        display: match[1] + " = " + out
    }
}

var TEMP_UNITS = {
    c: "C", "°c": "C", celsius: "C",
    f: "F", "°f": "F", fahrenheit: "F",
    k: "K", kelvin: "K"
}

function formatNumber(value, maxDecimals) {
    if (typeof value !== "number" || !isFinite(value)) {
        return null
    }
    const rounded = Math.abs(value) < 1e-12 ? 0 : value
    if (Number.isInteger(rounded) && Math.abs(rounded) < 1e15) {
        return String(rounded)
    }
    const decimals = maxDecimals === undefined ? 10 : maxDecimals
    let text = rounded.toFixed(decimals)
    if (text.indexOf(".") >= 0) {
        text = text.replace(/0+$/, "").replace(/\.$/, "")
    }
    return text === "-0" ? "0" : text
}

function convertTemp(value, from, to) {
    let celsius = value
    if (from === "F") {
        celsius = (value - 32) * 5 / 9
    } else if (from === "K") {
        celsius = value - 273.15
    }
    if (to === "C") {
        return celsius
    }
    if (to === "F") {
        return celsius * 9 / 5 + 32
    }
    return celsius + 273.15
}

function tryUnitConversion(text) {
    const match = /^\s*(-?\d+(?:\.\d+)?)\s*([a-zA-Z°/0-9]+)\s+(?:to|in)\s+([a-zA-Z°/0-9]+)\s*$/i.exec(text)
    if (!match) {
        return null
    }
    const value = parseFloat(match[1])
    if (!isFinite(value)) {
        return null
    }
    const fromKey = match[2].toLowerCase()
    const toKey = match[3].toLowerCase()

    const fromTemp = TEMP_UNITS[fromKey]
    const toTemp = TEMP_UNITS[toKey]
    if (fromTemp && toTemp) {
        const resultVal = convertTemp(value, fromTemp, toTemp)
        const formatted = formatNumber(resultVal, 4)
        if (formatted === null) {
            return null
        }
        const fromLabel = fromTemp === "K" ? "K" : ("°" + fromTemp)
        const toLabel = toTemp === "K" ? "K" : ("°" + toTemp)
        return {
            expression: match[1] + " " + fromLabel + " to " + toLabel,
            result: formatted,
            display: match[1] + " " + fromLabel + " = " + formatted + " " + toLabel
        }
    }

    const fromDef = UNIT_DEFS[fromKey]
    const toDef = UNIT_DEFS[toKey]
    if (fromDef && toDef && fromDef.cat === toDef.cat) {
        const resultVal = value * fromDef.factor / toDef.factor
        const formatted = formatNumber(resultVal, 4)
        if (formatted === null) {
            return null
        }
        return {
            expression: match[1] + " " + fromDef.label + " to " + toDef.label,
            result: formatted,
            display: match[1] + " " + fromDef.label + " = " + formatted + " " + toDef.label
        }
    }
    return null
}

function tryPercentOf(text) {
    const match = /^\s*(-?\d+(?:\.\d+)?)\s*%\s+of\s+(-?\d+(?:\.\d+)?)\s*$/i.exec(text)
    if (!match) {
        return null
    }
    const pct = parseFloat(match[1])
    const total = parseFloat(match[2])
    const formatted = formatNumber((pct / 100) * total, 6)
    if (formatted === null) {
        return null
    }
    const expr = text.trim()
    return { expression: expr, result: formatted, display: expr + " = " + formatted }
}

var FUNCTIONS = {
    sqrt: Math.sqrt,
    abs: Math.abs,
    round: Math.round,
    floor: Math.floor,
    ceil: Math.ceil,
    sin: Math.sin,
    cos: Math.cos,
    tan: Math.tan,
    log: function(x) { return Math.log(x) / Math.LN10 },
    ln: Math.log
}

var CONSTANTS = {
    pi: Math.PI,
    e: Math.E
}

function tokenize(input) {
    const tokens = []
    let i = 0
    while (i < input.length) {
        const ch = input[i]
        if (/\s/.test(ch)) {
            i++
            continue
        }
        if (/[0-9.]/.test(ch)) {
            let start = i
            let dots = 0
            while (i < input.length && (/[0-9]/.test(input[i]) || input[i] === ".")) {
                if (input[i] === ".") {
                    dots++
                }
                i++
            }
            if (dots > 1 || (i - start === 1 && input[start] === ".")) {
                return null
            }
            tokens.push({ type: "num", value: parseFloat(input.slice(start, i)) })
            continue
        }
        if (/[a-zA-Z]/.test(ch)) {
            let start = i
            while (i < input.length && /[a-zA-Z]/.test(input[i])) {
                i++
            }
            tokens.push({ type: "id", value: input.slice(start, i).toLowerCase() })
            continue
        }
        if ("+-*/%^()".indexOf(ch) >= 0) {
            tokens.push({ type: "op", value: ch })
            i++
            continue
        }
        return null
    }
    return tokens
}

function evaluateExpression(text) {
    const normalized = text.replace(/×/g, "*").replace(/÷/g, "/").replace(/−/g, "-")
    if (!/[+\-*/%^()]/.test(normalized) && !/\b(sqrt|abs|round|floor|ceil|sin|cos|tan|log|ln)\s*\(/i.test(normalized)) {
        return null
    }
    const tokens = tokenize(normalized)
    if (!tokens || tokens.length === 0) {
        return null
    }
    let pos = 0
    function peek() {
        return pos < tokens.length ? tokens[pos] : null
    }
    function consume() {
        return tokens[pos++]
    }

    function parseExpr() {
        let value = parseTerm()
        while (peek() && peek().type === "op" && (peek().value === "+" || peek().value === "-")) {
            const op = consume().value
            const rhs = parseTerm()
            value = op === "+" ? value + rhs : value - rhs
        }
        return value
    }

    function parseTerm() {
        let value = parsePower()
        while (peek() && peek().type === "op" && (peek().value === "*" || peek().value === "/" || peek().value === "%")) {
            const op = consume().value
            const rhs = parsePower()
            if (op === "*") {
                value = value * rhs
            } else if (op === "/") {
                if (rhs === 0) {
                    throw new Error("div0")
                }
                value = value / rhs
            } else {
                value = value % rhs
            }
        }
        return value
    }

    function parsePower() {
        const base = parseUnary()
        if (peek() && peek().type === "op" && peek().value === "^") {
            consume()
            return Math.pow(base, parsePower())
        }
        return base
    }

    function parseUnary() {
        if (peek() && peek().type === "op" && (peek().value === "+" || peek().value === "-")) {
            const op = consume().value
            const val = parseUnary()
            return op === "-" ? -val : val
        }
        return parsePrimary()
    }

    function parsePrimary() {
        const tok = peek()
        if (!tok) {
            throw new Error("eof")
        }
        if (tok.type === "num") {
            consume()
            return tok.value
        }
        if (tok.type === "id") {
            consume()
            if (peek() && peek().type === "op" && peek().value === "(" && FUNCTIONS[tok.value] !== undefined) {
                consume()
                const arg = parseExpr()
                if (!peek() || peek().type !== "op" || peek().value !== ")") {
                    throw new Error("paren")
                }
                consume()
                return FUNCTIONS[tok.value](arg)
            }
            if (CONSTANTS[tok.value] !== undefined) {
                return CONSTANTS[tok.value]
            }
            throw new Error("id")
        }
        if (tok.type === "op" && tok.value === "(") {
            consume()
            const val = parseExpr()
            if (!peek() || peek().type !== "op" || peek().value !== ")") {
                throw new Error("paren")
            }
            consume()
            return val
        }
        throw new Error("token")
    }

    let value
    try {
        value = parseExpr()
    } catch (_err) {
        return null
    }
    if (pos !== tokens.length) {
        return null
    }
    const formatted = formatNumber(value, 10)
    if (formatted === null) {
        return null
    }
    const trimmed = text.trim()
    return { expression: trimmed, result: formatted, display: trimmed + " = " + formatted }
}

function evaluate(rawQuery) {
    if (!rawQuery) {
        return null
    }
    const text = rawQuery.trim()
    if (text.length < 2) {
        return null
    }
    return tryBaseConversion(text) || tryCurrencyConversion(text) || tryUnitConversion(text) || tryPercentOf(text) || evaluateExpression(text)
}
