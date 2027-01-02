/*
 * Copyright (c) 2026, Heng Yuan
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "program.hpp"

#include "../runtime/levain_float.hpp"
#include "constructors.hpp"
#include "system.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <utility>

namespace levain
{
    Symbol*
    Program::addSymbol (SymbolKind kind, std::string name, Node* node)
    {
        m_symbols.push_back (Symbol{});
        Symbol* symbol = &m_symbols.back ();
        symbol->kind = kind;
        symbol->order = m_symbols.size ();
        symbol->name = std::move (name);
        symbol->node = node;
        return symbol;
    }

    namespace
    {
        bool
        hasClass (const Type* type, const Symbol* symbol)
        {
            if (type->is (TypeKind::Function))
            {
                return false; // what a lambda uses says nothing about what others see
            }
            while (type->is (TypeKind::Slice) || type->is (TypeKind::Optional) ||
                   type->is (TypeKind::Link))
            {
                type = type->element;
            }
            return type->symbol != nullptr &&
                   (type->symbol == symbol ||
                    (type->symbol->instance != nullptr && type->symbol->instance->has (symbol)));
        }
    }

    bool
    Instance::has (const Symbol* symbol) const
    {
        return std::any_of (types.begin (), types.end (),
                            [&] (const Type* type) { return hasClass (type, symbol); });
    }

    void
    Instance::addUse (const Node* node)
    {
        for (const Node* other : uses)
        {
            if (other->instance == node->instance &&
                other->tree->getModule () == node->tree->getModule ())
            {
                return;
            }
        }
        uses.push_back (node);
    }

    Instance*
    Program::addInstance (Instance instance)
    {
        m_instances.push_back (std::move (instance));
        return &m_instances.back ();
    }

    /** Names a field in place of its variable in a constructor: 'this.name' for 'name_'. */
    static std::string
    nameFields (std::string message)
    {
        for (std::size_t start = message.find ('\''); start != std::string::npos;
             start = message.find ('\'', start + 1))
        {
            std::size_t end = start + 1;
            while (end < message.size () &&
                   (std::isalnum ((unsigned char)message[end]) || message[end] == '_'))
            {
                ++end;
            }
            if (end == message.size () || (message[end] != '\'' && message[end] != '.'))
            {
                continue;
            }
            const std::string name = message.substr (start + 1, end - start - 1);
            if (name == BASE_NAME)
            {
                message.replace (start + 1, name.size (), "this");
            }
            else if (name.size () > 1 && name.back () == '_')
            {
                message.replace (start + 1, name.size (),
                                 "this." + name.substr (0, name.size () - 1));
            }
        }
        return message;
    }

    Diagnostic
    diagnoseInside (const Node* node, const char* name, std::string message)
    {
        if (node->instance != nullptr)
        {
            message += "\n    (in '" + node->instance->symbol->name + "')";
        }
        return Diagnostic{node->tree->getPath (),
                          node->lexeme.line,
                          node->lexeme.column,
                          name,
                          std::move (message),
                          node->instance,
                          ""};
    }

    Diagnostic
    diagnose (const Node* node, const char* name, std::string message)
    {
        // a 'synchronized' block has a variable that nobody wrote, for the context of what somebody
        // named
        static const std::string HIDDEN = "'locked_";
        for (std::size_t at = message.find (HIDDEN); at != std::string::npos;
             at = message.find (HIDDEN))
        {
            message.erase (at + 1, HIDDEN.size () - 1);
        }
        message = nameFields (std::move (message));
        if (node->instance != nullptr)
        {
            const Symbol* source = node->instance->source;
            if (source->owner != nullptr && source->owner->isInterface)
            {
                // a class that breaks what its interface says
                return diagnose (node->instance->use, name,
                                 message + " (from '" + source->name + "', " +
                                     node->tree->getPath () + ":" +
                                     std::to_string (node->lexeme.line) + ":" +
                                     std::to_string (node->lexeme.column) + ")");
            }
            // the template can be right, and only does not work with these types
            return diagnose (node->instance->use, name,
                             "'" + node->instance->symbol->name + "' does not work: " + message +
                                 " (" + node->tree->getPath () + ":" +
                                 std::to_string (node->lexeme.line) + ":" +
                                 std::to_string (node->lexeme.column) + ")");
        }
        return Diagnostic{node->tree->getPath (), node->lexeme.line, node->lexeme.column, name,
                          std::move (message)};
    }

    namespace
    {
        // no name starts with a digit, but for the numbers of a template, which follow a sign
        const std::pair<const char*, const char*> SIGNS[] = {
            {"<", "_0"}, {">", "_1"}, {", ", "_2"}, {"[max]", "_3"}, {"[]", "_4"},
            {"?", "_5"}, {"-", "_6"}, {"[", "_9"},  {"]", "_a"}};
    }

    std::string
    getNameOfId (const std::string& id)
    {
        std::string name;
        bool isInside = false; // of a module, after its own name
        bool isModule = !id.empty () && std::islower (static_cast<unsigned char> (id[0])) != 0;
        for (std::size_t i = 0; i < id.size (); ++i)
        {
            if (id[i] != '_' || i + 1 == id.size ())
            {
                name += id[i];
                continue;
            }
            const std::string code = id.substr (i, 2);
            const auto* sign =
                std::find_if (std::begin (SIGNS), std::end (SIGNS),
                              [&] (const auto& entry) { return entry.second == code; });
            bool isNext = std::isupper (static_cast<unsigned char> (id[i + 1])) != 0;
            if (code == "_7" || code == "_8")
            {
                name += code == "_7" ? '.' : '_';
                ++i;
            }
            else if (sign != std::end (SIGNS) &&
                     !(code == "_a" && name.find ('[') == std::string::npos))
            {
                name += sign->first;
                ++i;
                isInside = false;
                isModule = i + 1 < id.size () &&
                           std::islower (static_cast<unsigned char> (id[i + 1])) != 0;
            }
            else
            {
                // the class comes after its module, with the directories that it is in
                name += !isModule ? '.' : isInside ? '/' : ':';
                isInside = isModule;
                isModule = isModule && !isNext;
            }
        }
        return name;
    }

    std::string
    getId (std::string name)
    {
        // no part of a full name has a '_', so two names stay different
        int depth = 0;
        for (std::size_t i = 0; i < name.size (); ++i)
        {
            char c = name[i];
            depth += c == '<' ? 1 : c == '>' ? -1 : 0;
            if (c == '.' && depth > 0)
            {
                name.replace (i, 1, "_7"); // the value of an enum, as in Lamp<Color.RED>
                ++i;
            }
            else if (c == '_' && depth > 0)
            {
                name.replace (i, 1, "_8"); // such a value can have some of its own
                ++i;
            }
            else if (c == ':' || c == '/')
            {
                name[i] = '_';
            }
        }
        for (const auto& [sign, replacement] : SIGNS)
        {
            std::size_t found = name.find (sign);
            while (found != std::string::npos)
            {
                name.replace (found, std::string_view (sign).size (), replacement);
                found = name.find (sign, found);
            }
        }
        return name;
    }

    void
    Program::keepOnly (const std::set<const SyntaxTree*>& used)
    {
        for (std::vector<Symbol*>* symbols : {&classes, &functions, &templates})
        {
            symbols->erase (std::remove_if (symbols->begin (), symbols->end (),
                                            [&] (const Symbol* symbol)
                                            { return used.count (symbol->node->tree) == 0; }),
                            symbols->end ());
        }
        m_trees.erase (std::remove_if (m_trees.begin (), m_trees.end (),
                                       [&] (const SyntaxTree* tree)
                                       { return used.count (tree) == 0; }),
                       m_trees.end ());
    }

    std::string
    Program::getPlace (const Node* node) const
    {
        std::string line = std::to_string (node->lexeme.line);
        std::size_t count = 0; // of the files that somebody wrote for this program
        for (const SyntaxTree* tree : m_trees)
        {
            count += tree->getModule () != SYSTEM_MODULE ? 1 : 0;
        }
        bool isClear = count == 1 && node->tree->getModule () != SYSTEM_MODULE;
        return isClear ? "line " + line : node->tree->getPath () + ":" + line;
    }

    std::string
    Program::getSourceLine (const Node* node)
    {
        std::string_view source = node->tree->getSource ();
        std::size_t begin = node->tree->getLineStart (node->lexeme.line);
        std::string result;
        int depth = 0;
        do
        {
            std::size_t end = std::min (source.find ('\n', begin), source.size ());
            std::string_view text = source.substr (begin, end - begin);
            text.remove_prefix (std::min (text.find_first_not_of (" \t"), text.size ()));
            char quote = 0; // the one that ends the text or character that this is in
            std::size_t length = 0;
            for (; length < text.size (); ++length)
            {
                char c = text[length];
                if (quote != 0)
                {
                    length += c == '\\' ? 1 : 0;
                    quote = c == quote ? 0 : quote;
                }
                else if (c == '/' && text.substr (length, 2) == "//")
                {
                    break;
                }
                else
                {
                    quote = c == '"' || c == '\'' ? c : 0;
                    depth += c == '(' || c == '[' || c == '{' ? 1 : 0;
                    depth -= c == ')' || c == ']' || c == '}' ? 1 : 0;
                }
            }
            text = text.substr (0, length);
            text = text.substr (0, text.find_last_not_of (" \t\r") + 1);
            bool isFirst = result.empty () || result.back () == '(' || result.back () == '[';
            result += (isFirst || text.empty () ? "" : " ") + std::string (text);
            begin = end + 1;
        } while (depth > 0 && begin < source.size ());
        return result;
    }

    namespace
    {
        std::size_t
        getOffset (const Node* node)
        {
            return node->tree->getLineStart (node->lexeme.line) +
                   std::size_t (node->lexeme.column) - 1;
        }

        /** Where the last part of an expression starts. */
        std::size_t
        getLastOffset (const Node* node)
        {
            std::size_t last = node->lexeme.line == 0 ? 0 : getOffset (node);
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                last = std::max (last, getLastOffset (child));
            }
            return last;
        }

        /** The position after a text, a character or a comment that starts here, or the same
         * position. */
        std::size_t
        skipText (std::string_view source, std::size_t position)
        {
            if (source.substr (position, 2) == "//")
            {
                return std::min (source.find ('\n', position), source.size ());
            }
            char quote = source[position];
            if (quote != '"' && quote != '\'')
            {
                return position;
            }
            for (++position; position < source.size () && source[position] != quote; ++position)
            {
                position += source[position] == '\\' ? 1 : 0;
            }
            return std::min (position + 1, source.size ());
        }
    }

    std::pair<std::size_t, std::size_t>
    Program::findLambda (const Symbol* lambda)
    {
        std::string_view source = lambda->node->tree->getSource ();
        std::size_t arrow = getOffset (lambda->node);
        // there is nothing but types and names in front of the arrow
        std::size_t begin = arrow;
        std::vector<std::size_t> open;
        std::size_t position = getOffset (lambda->enclosing->node);
        while (position < arrow) // forwards, since a comment only shows where it starts
        {
            std::size_t next = skipText (source, position);
            if (next != position)
            {
                position = next;
                continue;
            }
            if (source[position] == '(')
            {
                open.push_back (position);
            }
            else if (source[position] == ')' && !open.empty ())
            {
                begin = open.back ();
                open.pop_back ();
            }
            ++position;
        }
        int depth = 0;
        // it is an argument, so it ends with a ',' or the ')' of the call; those of types come
        // before
        std::size_t last = getLastOffset (lambda->node->lastChild);
        std::size_t end = arrow;
        while (end < source.size ())
        {
            std::size_t next = skipText (source, end);
            if (next != end)
            {
                end = next;
                continue;
            }
            char c = source[end];
            depth += c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0;
            if (depth < 0 || (depth == 0 && c == ',' && end > last))
            {
                break;
            }
            ++end;
        }
        return {begin, end};
    }

    std::string
    Program::getLambdaText (const Symbol* lambda)
    {
        std::string_view source = lambda->node->tree->getSource ();
        auto [begin, end] = findLambda (lambda);
        std::string text;
        while (begin < end)
        {
            std::size_t next = skipText (source, begin);
            if (next == begin)
            {
                bool isSpace = std::isspace ((unsigned char)source[begin]) != 0;
                if (!isSpace || (!text.empty () && text.back () != ' '))
                {
                    text += isSpace ? ' ' : source[begin];
                }
                ++begin;
                continue;
            }
            text += source[begin] == '/' ? "" : source.substr (begin, next - begin);
            begin = next;
        }
        return text.substr (0, text.find_last_not_of (' ') + 1);
    }

    const Type*
    Program::getType (Type type)
    {
        std::string name = type.name;
        return &m_types.emplace (std::move (name), std::move (type)).first->second;
    }

    const Type*
    Program::getBasicType (std::string_view name)
    {
        static const Type BASIC_TYPES[] = {
            {TypeKind::Nothing, "nothing"},
            {TypeKind::None, "null"},
            {TypeKind::Bool, "bool"},
            {TypeKind::Char, "char", 32, false},
            {TypeKind::Str, "String"},
            {TypeKind::Int, "int8", 8, true},
            {TypeKind::Int, "int16", 16, true},
            {TypeKind::Int, "int32", 32, true},
            {TypeKind::Int, "int64", 64, true},
            {TypeKind::Int, "uint8", 8, false},
            {TypeKind::Int, "uint16", 16, false},
            {TypeKind::Int, "uint32", 32, false},
            {TypeKind::Int, "uint64", 64, false},
            {TypeKind::Float, "float16", 16},
            {TypeKind::Float, "bfloat16", 16},
            {TypeKind::Float, "float32", 32},
            {TypeKind::Float, "float64", 64},
        };
        for (const Type& type : BASIC_TYPES)
        {
            if (type.name == name)
            {
                return &type;
            }
        }
        return nullptr;
    }

    /** The name of an array. The brackets of the outer one come first, as in C++. */
    static std::string
    nameArray (const Type* element, const std::string& brackets)
    {
        const Type* inner = element;
        while (inner->is (TypeKind::Slice))
        {
            inner = inner->element;
        }
        return inner->name + brackets + element->name.substr (inner->name.size ());
    }

    const Type*
    Program::getSlice (const Type* element)
    {
        Type type{TypeKind::Slice, nameArray (element, "[]")};
        type.element = element;
        return getType (type);
    }

    const Type*
    Program::getCapped (const Type* element)
    {
        Type type{TypeKind::Slice, nameArray (element, "[max]")};
        type.element = element;
        type.isCapped = true;
        return getType (type);
    }

    const Type*
    Program::getFixed (const Type* element, std::int64_t length)
    {
        Type type{TypeKind::Slice, nameArray (element, "[" + std::to_string (length) + "]")};
        type.element = element;
        type.length = length;
        return getType (type);
    }

    const Type*
    Program::getConstant (const Type* type, const std::string& value, const Symbol* enumValue,
                          const Node* use)
    {
        // the same number is not the same constant for each type
        auto [found, isNew] =
            m_types.emplace ("const " + type->name + " " + value, Type{TypeKind::Constant, value});
        Type& constant = found->second;
        if (isNew)
        {
            SyntaxTree* tree = const_cast<SyntaxTree*> (use->tree);
            bool isNegative = value[0] == '-';
            Lexeme lexeme = use->lexeme;
            lexeme.text = std::string_view (constant.name).substr (isNegative ? 1 : 0);
            Node* literal = tree->create (enumValue != nullptr ? NodeKind::Name
                                          : value == "true"    ? NodeKind::True
                                          : value == "false"   ? NodeKind::False
                                                               : NodeKind::Number,
                                          lexeme);
            literal->type = type;
            literal->symbol = const_cast<Symbol*> (enumValue);
            if (isNegative)
            {
                lexeme.text = "-";
                Node* negative = tree->create (NodeKind::Unary, lexeme);
                negative->type = type;
                negative->firstChild = negative->lastChild = literal;
                literal = negative;
            }
            Node* node = tree->create (NodeKind::Const, use->lexeme);
            node->isPublic = true; // it is a part of the type
            node->firstChild = node->lastChild = literal;
            constant.element = type;
            constant.symbol = addSymbol (SymbolKind::Constant, value, node);
            constant.symbol->type = type;
        }
        return &constant;
    }

    const Type*
    Program::getFunction (Symbol* lambda)
    {
        Type type{TypeKind::Function, lambda->name};
        type.symbol = lambda;
        return getType (type);
    }

    std::string_view
    Program::keepName (std::string name)
    {
        m_names.push_back (std::move (name));
        return m_names.back ();
    }

    const Type*
    Program::getOptional (const Type* element)
    {
        Type type{TypeKind::Optional, element->name + "?"};
        type.element = element;
        return getType (type);
    }

    const Type*
    Program::getTask (const Type* result)
    {
        Type type{TypeKind::Task, std::string (TASK_NAME) + "<" + result->name + ">"};
        type.element = result;
        return getType (type);
    }

    const Type*
    Program::getLink (const Type* object)
    {
        Type type{TypeKind::Link, std::string (LINK_NAME) + "<" + object->name + ">"};
        type.element = object;
        return getType (type);
    }

    std::vector<const Symbol*>
    Program::getLinked () const
    {
        std::vector<const Symbol*> classes;
        for (const auto& [name, type] : m_types)
        {
            if (type.is (TypeKind::Link))
            {
                classes.push_back (type.element->symbol);
            }
        }
        return classes;
    }

    const Type*
    Program::getRange (const Type* element)
    {
        Type type{TypeKind::Range, "range of " + element->name};
        type.element = element;
        return getType (type);
    }

    std::string
    getBytes (const Node* string)
    {
        std::string_view text = string->lexeme.text;
        text = text.substr (1, text.size () - 2);
        std::string bytes;
        for (std::size_t i = 0; i < text.size (); ++i)
        {
            if (text[i] != '\\')
            {
                bytes += text[i];
                continue;
            }
            ++i;
            bytes += text[i] == 'n' ? '\n' : text[i] == 't' ? '\t' : text[i];
        }
        return bytes;
    }

    const Node*
    getChangedArray (const Node* call)
    {
        static const std::set<std::string> NAMES = {
            "append",      "appendAll", "insert",      "removeLast",  "removeAt", "removeSwap",
            "removeRange", "truncate",  "clear",       "resize",      "fill",     "swap",
            "reverse",     "reserve",   "shrinkToFit", "setMaxLength"};
        bool isChanging = call->kind == NodeKind::Call && call->symbol != nullptr &&
                          call->symbol->kind == SymbolKind::Builtin &&
                          NAMES.count (call->symbol->name) != 0;
        // int8.truncate (x) is another function
        const Node* values = isChanging ? call->firstChild->next : nullptr;
        bool isArray =
            values != nullptr && values->type != nullptr && values->type->is (TypeKind::Slice);
        return isArray ? values : nullptr;
    }

    Extent
    getExtent (const Node* call)
    {
        const std::string& name = call->symbol->name;
        if (name == "setMaxLength")
        {
            return Extent::Maximum;
        }
        bool isElements = name == "fill" || name == "swap" || name == "reverse" ||
                          name == "reserve" || name == "shrinkToFit";
        return isElements ? Extent::Elements : Extent::Length;
    }

    bool
    isSliceCall (const Node* node)
    {
        return node->kind == NodeKind::Call && node->symbol != nullptr &&
               node->symbol->kind == SymbolKind::Builtin && node->symbol->name == "slice";
    }

    const Node*
    findSlice (const Node* node)
    {
        node = valueOf (node);
        while (node->kind == NodeKind::Name && node->symbol->source != nullptr &&
               node->symbol->node->kind == NodeKind::Let)
        {
            node = node->symbol->source;
        }
        return isSliceCall (node) ? node : nullptr;
    }

    template <class Small>
    static std::optional<std::uint16_t>
    roundTo (double value, double lost)
    {
        Small small (Small::makeOdd (value, lost));
        return small.isInfinite () ? std::nullopt : std::optional<std::uint16_t> (small.getBits ());
    }

    std::optional<std::uint16_t>
    roundNumber (const std::string& digits, const Type* type)
    {
        double value = std::strtod (digits.c_str (), nullptr);
        if (!std::isfinite (value))
        {
            return std::nullopt;
        }
        // rounding twice could give another result, so compare it with all of its digits
        std::vector<char> buffer (1500);
        std::snprintf (buffer.data (), buffer.size (), "%.1100f", value);
        std::string rounded (buffer.data ());
        std::string exact = digits.find ('.') == std::string::npos ? digits + "." : digits;
        exact.erase (0, std::min (exact.find_first_not_of ('0'), exact.size ()));
        rounded.erase (0, std::min (rounded.find_first_not_of ('0'), rounded.size ()));
        std::size_t before = exact.find ('.');
        std::size_t beforeRounded = rounded.find ('.');
        std::size_t length = std::max (exact.size (), rounded.size ()) + 1;
        exact.resize (length, '0');
        rounded.resize (length, '0');
        int order =
            before != beforeRounded ? (before < beforeRounded ? -1 : 1) : exact.compare (rounded);
        return type->name == "bfloat16" ? roundTo<lv::BFloat16> (value, order)
                                        : roundTo<lv::Float16> (value, order);
    }

    bool
    takesOut (const Node* call)
    {
        if (getChangedArray (call) == nullptr)
        {
            return false;
        }
        const std::string& name = call->symbol->name;
        return name == "removeLast" || name == "removeAt" || name == "removeSwap";
    }

    bool
    findNumber (const Node* node, std::string& number)
    {
        if (node->kind == NodeKind::Name && node->symbol != nullptr)
        {
            if (node->symbol->kind == SymbolKind::EnumValue)
            {
                number = node->symbol->number;
                return true;
            }
            return node->symbol->kind == SymbolKind::Constant &&
                   findNumber (node->symbol->node->lastChild, number);
        }
        if (node->kind == NodeKind::Character)
        {
            number = std::to_string (*getCharacter (node->lexeme.text));
            return true;
        }
        bool isNegative = node->kind == NodeKind::Unary && node->lexeme.text == "-";
        const Node* literal = isNegative ? node->firstChild : node;
        if (literal->kind != NodeKind::Number ||
            literal->lexeme.text.find ('.') != std::string_view::npos)
        {
            return false;
        }
        std::string digits;
        for (char c : literal->lexeme.text)
        {
            if (c != '_')
            {
                digits += c;
            }
        }
        bool isHex = digits.compare (0, 2, "0x") == 0;
        number = std::to_string (
            std::strtoull (digits.c_str () + (isHex ? 2 : 0), nullptr, isHex ? 16 : 10));
        if (isNegative && number != "0")
        {
            number = "-" + number;
        }
        return true;
    }

    bool
    coversAll (const Node* statement)
    {
        std::set<std::string> numbers;
        for (const Node* part = statement->firstChild->next; part != nullptr; part = part->next)
        {
            for (const Node* label = part->firstChild->firstChild; label != nullptr;
                 label = label->next)
            {
                std::string number;
                if (label->kind == NodeKind::Default)
                {
                    return true;
                }
                if (findNumber (label, number))
                {
                    numbers.insert (number);
                }
            }
        }
        const Type* type = statement->firstChild->type;
        return type->is (TypeKind::Enum) && numbers.size () == type->symbol->values.size ();
    }

    bool
    hasBreak (const Node* code)
    {
        if (code->kind == NodeKind::Break)
        {
            return true;
        }
        if (code->kind == NodeKind::For || code->kind == NodeKind::Count ||
            code->kind == NodeKind::While || code->kind == NodeKind::Switch)
        {
            return false;
        }
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (hasBreak (child))
            {
                return true;
            }
        }
        return false;
    }

    bool
    leavesCase (const Node* body)
    {
        const Node* last = body->lastChild;
        if (last == nullptr)
        {
            return false;
        }
        if (last->kind == NodeKind::Block)
        {
            return leavesCase (last);
        }
        if (last->kind == NodeKind::If)
        {
            // both sides have to leave it, where the other one can be an 'if' again
            const Node* first = last->firstChild->next;
            const Node* second = first->next;
            while (second != nullptr && second->kind == NodeKind::If && leavesCase (first))
            {
                first = second->firstChild->next;
                second = first->next;
            }
            return second != nullptr && second->kind != NodeKind::If && leavesCase (first) &&
                   leavesCase (second);
        }
        if (last->kind == NodeKind::Try && last->isAdded)
        {
            return leavesCase (last->firstChild); // it only releases something after the rest
        }
        return last->kind == NodeKind::Break || last->kind == NodeKind::Return ||
               last->kind == NodeKind::Continue || last->kind == NodeKind::Throw;
    }

    bool
    checksWhole (const Symbol* function)
    {
        // releasing an object has to work even then
        return function->owner != nullptr && function->enclosing == nullptr &&
               !function->node->isStatic && !isInvariant (function) &&
               !function->owner->isInterface && !worksIfBroken (function) &&
               !getInvariants (function->owner).empty ();
    }

    unsigned
    getErrorKinds (const Symbol* symbol)
    {
        static const std::map<std::string, unsigned> kinds = {
            {"CheckError", CHECK_ERROR},
            {"ContractError", CONTRACT_ERROR},
            {"IndexError", INDEX_ERROR},
            {"ArithmeticError", ARITHMETIC_ERROR},
            {"BrokenObjectError", BROKEN_OBJECT_ERROR},
            {"OutOfMemoryError", OUT_OF_MEMORY_ERROR},
            {"TimeoutError", TIMEOUT_ERROR}};
        auto found = kinds.find (std::string (symbol->node->lexeme.text));
        return found == kinds.end () ? unsigned (ALL_ERRORS) : found->second;
    }

    ErrorKind
    getErrorKind (const Node* condition)
    {
        return condition->error != nullptr         ? ErrorKind (getErrorKinds (condition->error))
               : condition->kind == NodeKind::Call ? CHECK_ERROR
                                                   : CONTRACT_ERROR;
    }

    bool
    catchesErrors (const Node* handler)
    {
        return handler->kind == NodeKind::Catch && handler->firstChild != nullptr &&
               handler->firstChild->symbol != nullptr && handler->firstChild->symbol->isError;
    }

    bool
    keepsErrors (const Node* statement)
    {
        if (statement->kind != NodeKind::Try)
        {
            return false;
        }
        for (const Node* part = statement->firstChild; part != nullptr; part = part->next)
        {
            if (catchesErrors (part))
            {
                return true;
            }
        }
        return false;
    }

    const Node*
    getSent (const Node* call)
    {
        const bool isSend =
            call->kind == NodeKind::Call && call->symbol != nullptr &&
            call->symbol->kind == SymbolKind::Function && call->symbol->owner != nullptr &&
            isQueueType (call->symbol->owner->type) && call->symbol->node->lexeme.text == "send";
        // what is no name is a new message
        const Node* message = isSend ? valueOf (call->lastChild) : nullptr;
        return message != nullptr && message->kind == NodeKind::Name ? message : nullptr;
    }

    std::vector<const Node*>
    getHandedOver (const Node* statement)
    {
        std::vector<const Node*> names;
        bool isReturn = statement->kind == NodeKind::Return;
        bool isKept = statement->kind == NodeKind::Assign && statement->isAdded &&
                      statement->lastChild->kind == NodeKind::Call;
        if (statement->kind == NodeKind::CallStatement)
        {
            if (const Node* sent = getSent (statement->firstChild))
            {
                names.push_back (sent);
            }
            return names;
        }
        const bool isReplacing =
            statement->kind == NodeKind::Assign && holdsContext (statement->firstChild->type);
        if ((!isReturn && !isKept && !isReplacing && statement->kind != NodeKind::Let) ||
            statement->firstChild == nullptr)
        {
            return names;
        }
        const Node* value = valueOf (isReturn ? statement->firstChild : statement->lastChild);
        auto isOwner = [] (const Node* node)
        {
            return node->kind == NodeKind::Name && node->symbol != nullptr &&
                   (node->symbol->isOwner || holdsContext (node->symbol->type));
        };
        if (isKept)
        {
            // what 'complete' hands over
            if (isOwner (value->lastChild))
            {
                names.push_back (value->lastChild);
            }
            return names;
        }
        if ((isReturn || isReplacing) && !value->isMarked && isOwner (value))
        {
            names.push_back (value);
        }
        if (value->kind == NodeKind::Call && value->symbol->kind == SymbolKind::Class)
        {
            if (value->isWhole && value->declaredType != nullptr && isOwner (value->declaredType))
            {
                names.push_back (value->declaredType); // with all of its fields
            }
            const Node* child = value->firstChild->next;
            for (const Symbol* field : value->symbol->fields)
            {
                if (!field->isReference && isOwner (valueOf (child)))
                {
                    names.push_back (valueOf (child));
                }
                child = child->next;
            }
        }
        return names;
    }

    bool
    isPlain (const Type* type)
    {
        if (type->is (TypeKind::Optional))
        {
            type = type->element;
        }
        return type->is (TypeKind::Bool) || type->is (TypeKind::Int) || type->is (TypeKind::Enum) ||
               type->is (TypeKind::Float) || type->is (TypeKind::Char) ||
               type->is (TypeKind::Str) || type->is (TypeKind::Link);
    }

    bool
    holdsReferences (const Type* type)
    {
        while (type->is (TypeKind::Optional) || type->is (TypeKind::Slice))
        {
            type = type->element;
        }
        if (!type->is (TypeKind::Class))
        {
            return false;
        }
        // an object with a reference is never a part of another one
        for (const Symbol* field : type->symbol->fields)
        {
            if (field->isReference)
            {
                return true;
            }
        }
        return false;
    }

    bool
    holdsMutableReferences (const Type* type)
    {
        if (!type->is (TypeKind::Class))
        {
            return false;
        }
        for (const Symbol* field : type->symbol->fields)
        {
            if (field->isReference && (field->isMutable || holdsMutableReferences (field->type)))
            {
                return true;
            }
        }
        return false;
    }

    bool
    ByName::operator() (const Symbol* left, const Symbol* right) const
    {
        return left->name < right->name;
    }

    bool
    ByOrder::operator() (const Symbol* left, const Symbol* right) const
    {
        return left->order < right->order;
    }

    const Symbol*
    getCalled (const Node* node)
    {
        if (node->symbol == nullptr)
        {
            return nullptr;
        }
        if (node->kind == NodeKind::Name)
        {
            return node->symbol->maker;
        }
        bool isFunction =
            node->kind == NodeKind::Call && node->symbol->kind == SymbolKind::Function;
        return isFunction ? node->symbol : nullptr;
    }

    const Symbol*
    getThrowing (const Node* node)
    {
        if (node->kind == NodeKind::Get)
        {
            return node->symbol->node->lastChild->firstChild->symbol;
        }
        return node->isStarted ? nullptr : getCalled (node);
    }

    const Node*
    valueOf (const Node* argument)
    {
        return argument->kind == NodeKind::Argument ? argument->firstChild : argument;
    }

    bool
    isReferenceCall (const Node* node)
    {
        return node->kind == NodeKind::Call && node->symbol != nullptr &&
               (node->symbol->kind == SymbolKind::Function ||
                node->symbol->kind == SymbolKind::Builtin) &&
               node->symbol->isReference;
    }

    namespace
    {
        /** What a place is a part of, or nothing. */
        const Node*
        getOuter (const Node* place)
        {
            switch (place->kind)
            {
                case NodeKind::Member:
                case NodeKind::Index:
                case NodeKind::Argument:
                    return place->firstChild;
                case NodeKind::Call:
                    return isReferenceCall (place) ? place->firstChild->next : nullptr;
                default:
                    return nullptr;
            }
        }
    }

    bool
    isLarge (const Type* type)
    {
        // an array that grows must not be counted by a name that is not used any more
        return type->is (TypeKind::Class) || type->is (TypeKind::Slice) ||
               (type->is (TypeKind::Optional) && isLarge (type->element));
    }

    bool
    canReplaceTexts (const Symbol* function)
    {
        return function->changesSingletons ||
               std::any_of (function->parameters.begin (), function->parameters.end (),
                            [] (const Symbol* parameter)
                            {
                                return (parameter->isMutable && holdsPointers (parameter->type)) ||
                                       holdsMutableReferences (parameter->type);
                            });
    }

    bool
    isReferenceInCpp (const Node* let)
    {
        const Symbol* symbol = let->symbol;
        if (symbol->isElement)
        {
            return true;
        }
        if (canBeOpen (symbol->type) && let->lastChild->type != symbol->type)
        {
            return false; // the name keeps the object itself
        }
        // an object is not copied, unless it is a part of something without a name
        bool isPart = !symbol->isMutable && getRoot (let->lastChild) != nullptr;
        return (isPart && isLarge (symbol->type)) || symbol->isBorrowed;
    }

    const Node*
    getRoot (const Node* place)
    {
        while (place != nullptr && place->kind != NodeKind::Name)
        {
            place = getOuter (place);
        }
        return place;
    }

    Overlap
    getOverlap (const Node* first, const Node* second)
    {
        auto getSteps = [] (const Node* place)
        {
            std::vector<const Node*> steps;
            for (; place->kind == NodeKind::Member || place->kind == NodeKind::Index;
                 place = place->firstChild)
            {
                steps.insert (steps.begin (), place);
            }
            steps.insert (steps.begin (), place);
            return steps;
        };
        std::vector<const Node*> left = getSteps (first);
        std::vector<const Node*> right = getSteps (second);
        if (left[0]->kind != NodeKind::Name || right[0]->kind != NodeKind::Name)
        {
            return Overlap::Unknown;
        }
        for (std::size_t i = 1; i < left.size () && i < right.size (); ++i)
        {
            if (left[i]->kind == NodeKind::Index)
            {
                bool areLast = i + 1 == left.size () && i + 1 == right.size ();
                return areLast ? Overlap::SameIndex : Overlap::Unknown;
            }
            const Symbol* owner = left[i]->firstChild->type->symbol;
            for (const Node* step : {left[i], right[i]})
            {
                if (owner->findField (step->lexeme.text)->isReference)
                {
                    return Overlap::Unknown; // two of them can refer to the same object
                }
            }
            if (left[i]->lexeme.text != right[i]->lexeme.text)
            {
                return Overlap::Never;
            }
        }
        return Overlap::Unknown; // one is a part of the other
    }

    bool
    isHandedOut (const Node* place)
    {
        for (; place != nullptr; place = getOuter (place))
        {
            if (isReferenceCall (place) && place->symbol->isMutable)
            {
                return true;
            }
        }
        return false;
    }

    namespace
    {
        /** Which part of a context a function of it gives: its content, or what a link leads to. */
        const Symbol*
        getPartOfContext (const Node* call, const Symbol* context)
        {
            if (isLinkCall (call))
            {
                return context->linked;
            }
            if (call->symbol->owner != context)
            {
                return nullptr; // a function of somebody else
            }
            const std::string name = call->symbol->name.substr (context->name.size () + 1);
            if (name == "getContent" || name == "getMutableContent")
            {
                return context->findField ("content");
            }
            return name.compare (0, 4, "get<") == 0 || name.compare (0, 11, "getMutable<") == 0
                       ? context->linked
                       : nullptr;
        }
    }

    const Node*
    findContextPart (const Node* place)
    {
        for (; place != nullptr; place = getOuter (place))
        {
            if (place->kind != NodeKind::Call || !isReferenceCall (place))
            {
                continue;
            }
            const Symbol* owner = place->symbol->owner;
            if (owner == nullptr || !isContextType (owner->type))
            {
                continue;
            }
            const std::string name = place->symbol->name.substr (owner->name.size () + 1);
            if (name == "getContent" || name == "getMutableContent" || isLinkedPart (place))
            {
                return place;
            }
        }
        return nullptr;
    }

    bool
    isInContext (const Node* place)
    {
        for (; place != nullptr; place = getOuter (place))
        {
            if (isContextType (place->type))
            {
                return true;
            }
        }
        return false;
    }

    bool
    isLinkedPart (const Node* call)
    {
        const std::string name = call->symbol->name.substr (call->symbol->owner->name.size () + 1);
        return name.compare (0, 4, "get<") == 0 || name.compare (0, 11, "getMutable<") == 0;
    }

    bool
    isApart (const Node* handedOut, const Node* place)
    {
        const Node* changed = findContextPart (handedOut);
        if (changed == nullptr)
        {
            return false;
        }
        const Node* other = findContextPart (place);
        const Node* context = getOuter (changed);
        if (other == nullptr)
        {
            return getOverlap (context, place) == Overlap::Never;
        }
        return isLinkedPart (changed) || isLinkedPart (other) ||
               getOverlap (context, getOuter (other)) == Overlap::Never;
    }

    std::vector<const Node*>
    findPlacesIn (const Node* node)
    {
        std::vector<const Node*> places;
        auto addAll = [&] (const Node* child)
        {
            for (; child != nullptr; child = child->next)
            {
                // these are statements of their own, or say something about the loop
                if (child->kind != NodeKind::Block && child->kind != NodeKind::If &&
                    child->kind != NodeKind::Catch && child->kind != NodeKind::Finally &&
                    child->kind != NodeKind::Case && child->kind != NodeKind::Invariants)
                {
                    std::vector<const Node*> more = findPlacesIn (child);
                    places.insert (places.end (), more.begin (), more.end ());
                }
            }
        };
        const Node* root = getRoot (node);
        if (root == nullptr)
        {
            addAll (node->firstChild);
            return places;
        }
        if (root->symbol != nullptr)
        {
            places.push_back (node);
        }
        // the index, and the other arguments of a call, are no part of the place
        for (; node != root; node = getOuter (node))
        {
            addAll (getOuter (node)->next);
        }
        return places;
    }

    bool
    isUsedApart (const Node* handedOut, const Node* expression)
    {
        const Symbol* variable = getRoot (handedOut)->symbol;
        for (const Node* place : findPlacesIn (expression))
        {
            if (getRoot (place)->symbol == variable && !isApart (handedOut, place))
            {
                return false;
            }
        }
        return true;
    }

    std::vector<std::pair<const Node*, const Node*>>
    findLinkPairs (const Node* call)
    {
        struct Linked
        {
            const Node* part;
            bool canChange;
        };
        std::vector<Linked> all;
        std::vector<std::pair<const Node*, const Node*>> pairs;
        const Node* argument = call->firstChild->next;
        for (const Symbol* parameter : call->symbol->parameters)
        {
            const Node* part = findContextPart (valueOf (argument));
            argument = argument->next;
            if (part == nullptr || !isLinkedPart (part) ||
                (!parameter->isMutable && isPlain (parameter->type)))
            {
                continue; // what is plain is a copy
            }
            for (const Linked& other : all)
            {
                // an object has one class, if no others inherit from it
                const bool canBeSame = part->type == other.part->type || isOpen (part->type) ||
                                       isOpen (other.part->type);
                if ((parameter->isMutable || other.canChange) && canBeSame &&
                    getRoot (part)->symbol == getRoot (other.part)->symbol &&
                    getOverlap (getOuter (part), getOuter (other.part)) != Overlap::Never)
                {
                    pairs.emplace_back (valueOf (other.part->firstChild->next->next),
                                        valueOf (part->firstChild->next->next));
                }
            }
            all.push_back (Linked{part, parameter->isMutable});
        }
        return pairs;
    }

    const Symbol*
    getFirstField (const Node* place)
    {
        const Node* part = nullptr;
        while (place != nullptr && place->kind != NodeKind::Name)
        {
            part = place;
            place = getOuter (place);
        }
        if (place == nullptr || part == nullptr)
        {
            return nullptr;
        }
        if (part->kind == NodeKind::Call && isContextType (place->type))
        {
            return getPartOfContext (part, place->type->symbol);
        }
        if (part->kind != NodeKind::Member || !place->type->is (TypeKind::Class))
        {
            return nullptr;
        }
        return place->type->symbol->findField (part->lexeme.text);
    }

    bool
    isOpen (const Type* type)
    {
        return type->is (TypeKind::Class) && type->symbol->isOpen;
    }

    bool
    canBeOpen (const Type* type)
    {
        return isOpen (type->is (TypeKind::Optional) ? type->element : type);
    }

    namespace
    {
        bool
        isA (const Symbol* symbol, const Symbol* base, std::set<const Symbol*>& seen)
        {
            for (; symbol != nullptr && seen.insert (symbol).second; symbol = symbol->base)
            {
                if (symbol == base)
                {
                    return true;
                }
                for (const Symbol* interface : symbol->open)
                {
                    if (base->isInterface && isA (interface, base, seen))
                    {
                        return true;
                    }
                }
            }
            return false;
        }
    }

    bool
    isA (const Type* type, const Type* base)
    {
        if (type == base)
        {
            return true;
        }
        std::set<const Symbol*> seen; // many ways can lead to the same interface
        return type->is (TypeKind::Class) && base->is (TypeKind::Class) &&
               isA (type->symbol, base->symbol, seen);
    }

    bool
    isA (const Symbol* symbol, const Symbol* base)
    {
        std::set<const Symbol*> seen;
        return isA (symbol, base, seen);
    }

    bool
    isTasks (const Node* statement)
    {
        const Node* last = statement->lastChild;
        const Node* first = statement->kind == NodeKind::Try && last->kind == NodeKind::Finally
                                ? last->firstChild->firstChild
                                : nullptr;
        return first != nullptr && first->kind == NodeKind::Join && first->next == nullptr;
    }

    bool
    isParallel (const Node* statement)
    {
        if (statement->kind != NodeKind::For)
        {
            return false;
        }
        for (const Node* mark = statement->firstChild->firstChild; mark != nullptr;
             mark = mark->next)
        {
            if (mark->kind == NodeKind::Annotation && mark->lexeme.text == "parallel")
            {
                return true;
            }
        }
        return false;
    }

    bool
    isLimit (const Node* part)
    {
        return part->declaredType == nullptr;
    }

    bool
    isLimited (const Node* statement)
    {
        const Node* last = statement->lastChild;
        return statement->kind == NodeKind::Try && catchesErrors (last) &&
               getErrorKinds (last->firstChild->symbol) == TIMEOUT_ERROR;
    }

    bool
    startsWithJoin (const Node* last)
    {
        const Node* first = last->firstChild->firstChild;
        return first != nullptr && first->kind == NodeKind::Join;
    }

    std::vector<const Node*>
    findStarts (const Node* code)
    {
        std::vector<const Node*> starts;
        for (const Node* child = code->firstChild; child != nullptr; child = child->next)
        {
            if (child->kind == NodeKind::Start)
            {
                starts.push_back (child);
            }
            else if (!isTasks (child))
            {
                std::vector<const Node*> more = findStarts (child);
                starts.insert (starts.end (), more.begin (), more.end ());
            }
        }
        return starts;
    }

    bool
    isTransactionType (const Type* type)
    {
        return type != nullptr && type->is (TypeKind::Class) &&
               type->symbol->name == std::string (SYSTEM_MODULE) + ":" + TRANSACTION_NAME;
    }

    bool
    isContextType (const Type* type)
    {
        static const std::string START = std::string (SYSTEM_MODULE) + ":" + CONTEXT_NAME + "<";
        return type != nullptr && type->is (TypeKind::Class) &&
               type->symbol->name.compare (0, START.size (), START) == 0;
    }

    bool
    isSharedType (const Type* type)
    {
        static const std::string START =
            std::string (SYSTEM_MODULE) + ":" + SHARED_CONTEXT_NAME + "<";
        return isReadWriteType (type) || isPublishedType (type) ||
               (type != nullptr && type->is (TypeKind::Class) &&
                type->symbol->name.compare (0, START.size (), START) == 0);
    }

    bool
    isReadWriteType (const Type* type)
    {
        static const std::string START =
            std::string (SYSTEM_MODULE) + ":" + READ_WRITE_CONTEXT_NAME + "<";
        return type != nullptr && type->is (TypeKind::Class) &&
               type->symbol->name.compare (0, START.size (), START) == 0;
    }

    bool
    isPublishedType (const Type* type)
    {
        static const std::string START =
            std::string (SYSTEM_MODULE) + ":" + PUBLISHED_CONTEXT_NAME + "<";
        return type != nullptr && type->is (TypeKind::Class) &&
               type->symbol->name.compare (0, START.size (), START) == 0;
    }

    bool
    isVersion (const Node* locked)
    {
        return locked->kind == NodeKind::Locked && locked->isConst &&
               isPublishedType (locked->firstChild->type);
    }

    bool
    isQueueType (const Type* type)
    {
        static const std::string START =
            std::string (SYSTEM_MODULE) + ":" + MESSAGE_QUEUE_NAME + "<";
        return type != nullptr && type->is (TypeKind::Class) &&
               type->symbol->name.compare (0, START.size (), START) == 0;
    }

    bool
    isAtomicType (const Type* type)
    {
        static const std::string START = std::string (SYSTEM_MODULE) + ":" + ATOMIC_NAME + "<";
        return type != nullptr && type->is (TypeKind::Class) &&
               type->symbol->name.compare (0, START.size (), START) == 0;
    }

    bool
    isForTasks (const Type* type)
    {
        return isSharedType (type) || isQueueType (type) || isAtomicType (type);
    }

    bool
    isSharedCall (const Node* node)
    {
        if (node->kind != NodeKind::Call || node->symbol == nullptr ||
            node->symbol->kind != SymbolKind::Builtin)
        {
            return false;
        }
        const std::string& name = node->symbol->name;
        return name == "memorySend" || name == "memoryWait" || name == "memoryWaitFirst" ||
               name == "memoryTake" || name == "memoryFinish" || name == "atomicGet" ||
               name == "atomicSet" || name == "atomicGetAndAdd" || name == "atomicCompareAndSet";
    }

    bool
    usesShared (const Node* node)
    {
        if (!isSharedCall (node) || node->symbol->name != "memoryWaitFirst")
        {
            return isSharedCall (node);
        }
        const Node* first = node->firstChild->next; // the limit comes last
        return first != nullptr && isQueueType (first->type);
    }

    namespace
    {
        bool
        hasMark (const Symbol* symbol, std::string_view name)
        {
            for (const Node* mark = symbol->node->firstChild->firstChild; mark != nullptr;
                 mark = mark->next)
            {
                if (mark->kind == NodeKind::Annotation && mark->lexeme.text == name)
                {
                    return true;
                }
            }
            return false;
        }
    }

    bool
    isMarkedShared (const Symbol* symbol)
    {
        return hasMark (symbol, "shared");
    }

    bool
    isImmutable (const Symbol* symbol)
    {
        return hasMark (symbol, "immutable");
    }

    namespace
    {
        bool
        canHaveHeirs (const Symbol* symbol)
        {
            if (symbol->isSingleton)
            {
                return false; // nobody can inherit from it
            }
            return symbol->isInterface || symbol->base != nullptr ||
                   std::any_of (symbol->members.begin (), symbol->members.end (),
                                [] (const auto& member) { return member.second->isVirtual; });
        }

        bool
        hasRelease (const Symbol* symbol)
        {
            static const std::string NAME = std::string (SYSTEM_MODULE) + ":Releasable";
            return symbol != nullptr && (symbol->name == NAME || hasRelease (symbol->base) ||
                                         std::any_of (symbol->interfaces.begin (),
                                                      symbol->interfaces.end (), hasRelease));
        }

        std::string
        describeRelease (const Symbol* symbol)
        {
            return "'" + symbol->name + "' is 'Releasable', and releasing changes it";
        }

        std::string findUnshared (const Symbol* symbol, std::set<const Symbol*>& seen);

        /** What keeps several tasks from using a value that is 'const'. */
        std::string
        findUnshared (const Type* type, std::set<const Symbol*>& seen)
        {
            while (type->is (TypeKind::Optional) || type->is (TypeKind::Slice))
            {
                type = type->element;
            }
            if (type->is (TypeKind::Link))
            {
                return "a link only works with its own context";
            }
            if (!type->is (TypeKind::Class) || isForTasks (type))
            {
                return "";
            }
            return findUnshared (type->symbol, seen);
        }

        std::string
        findUnshared (const Symbol* field, const Type* type, std::set<const Symbol*>& seen)
        {
            if (type == nullptr)
            {
                return ""; // that was an error already
            }
            if (field->isReference &&
                (field->isMutable || !type->is (TypeKind::Class) || !type->symbol->isSingleton))
            {
                return "'" + field->name + "' refers to what somebody else has and can change";
            }
            if (field->isReference)
            {
                for (const Symbol* part : type->symbol->fields)
                {
                    if (part->isMutable)
                    {
                        return "'" + part->name + "' of '" + type->name + "' can change";
                    }
                }
            }
            return findUnshared (type, seen);
        }

        std::string
        findUnshared (const Symbol* symbol, std::set<const Symbol*>& seen)
        {
            if (!seen.insert (symbol).second)
            {
                return ""; // an object can have others of its class
            }
            if (hasRelease (symbol))
            {
                return describeRelease (symbol);
            }
            if (canHaveHeirs (symbol) && !isMarkedShared (symbol) && !isImmutable (symbol))
            {
                return "nobody knows what classes add that inherit from '" + symbol->name +
                       "', since it is not '@shared'";
            }
            for (const Symbol* field : symbol->fields)
            {
                const std::string reason = findUnshared (field, field->type, seen);
                if (!reason.empty ())
                {
                    return reason;
                }
            }
            return "";
        }
    }

    namespace
    {
        std::string
        findChanging (const Symbol* field, std::set<const Symbol*>& seen)
        {
            const Type* type = field->type;
            if (type == nullptr)
            {
                return ""; // that was an error already
            }
            if (field->isReference)
            {
                return "'" + field->name + "' refers to what somebody else has";
            }
            while (type->is (TypeKind::Optional) || type->is (TypeKind::Slice))
            {
                type = type->element;
            }
            if (type->is (TypeKind::Link))
            {
                return "what the link '" + field->name + "' leads to can change";
            }
            if (isForTasks (type) || isContextType (type))
            {
                return "'" + field->name + "' is there for changes";
            }
            if (!type->is (TypeKind::Class) || !seen.insert (type->symbol).second)
            {
                return "";
            }
            if (isImmutable (type->symbol))
            {
                return ""; // that is checked there
            }
            if (hasRelease (type->symbol))
            {
                return describeRelease (type->symbol);
            }
            if (canHaveHeirs (type->symbol))
            {
                return "nobody knows what classes add that inherit from '" + type->name +
                       "', since it is not '@immutable'";
            }
            for (const Symbol* part : type->symbol->fields)
            {
                const std::string reason = findChanging (part, seen);
                if (!reason.empty ())
                {
                    return reason;
                }
            }
            return "";
        }
    }

    std::string
    getChanging (const Symbol* field)
    {
        std::set<const Symbol*> seen;
        return findChanging (field, seen);
    }

    std::string
    getUnsharedField (const Symbol* field)
    {
        if (field->isMutable && !field->isReference)
        {
            return "'" + field->name + "' can change";
        }
        std::set<const Symbol*> seen;
        return findUnshared (field, field->type, seen);
    }

    std::string
    getUnshared (const Symbol* symbol)
    {
        for (const Symbol* field : symbol->fields)
        {
            const std::string reason = getUnsharedField (field);
            if (!reason.empty ())
            {
                return reason;
            }
        }
        return hasRelease (symbol) ? describeRelease (symbol) : "";
    }

    std::vector<const Node*>
    getLocks (const Node* block)
    {
        std::vector<const Node*> locks;
        if (block->kind != NodeKind::Block || block->firstChild == nullptr)
        {
            return locks;
        }
        for (const Node* let = block->firstChild->next;
             let != nullptr && let->kind == NodeKind::Let &&
             let->lastChild->kind == NodeKind::Locked;
             let = let->next)
        {
            locks.push_back (let);
        }
        return locks;
    }

    bool
    changesLocked (const Node* block)
    {
        const std::vector<const Node*> locks = getLocks (block);
        return std::any_of (locks.begin (), locks.end (),
                            [] (const Node* locked) { return !locked->isConst; });
    }

    bool
    isLinkCall (const Node* node)
    {
        if (node->kind != NodeKind::Call || node->symbol == nullptr ||
            node->symbol->kind != SymbolKind::Builtin)
        {
            return false;
        }
        const std::string& name = node->symbol->name;
        return name == "memoryAdd" || name == "memoryContains" || name == "memoryGet" ||
               name == "memoryGetMutable";
    }

    bool
    holdsContext (const Type* type, bool countsShared)
    {
        while (type != nullptr && (type->is (TypeKind::Optional) || type->is (TypeKind::Slice)))
        {
            type = type->element;
        }
        if (type == nullptr || !type->is (TypeKind::Class))
        {
            return false;
        }
        if (isContextType (type) || isForTasks (type))
        {
            return countsShared || !isForTasks (type);
        }
        // an array of its own class is no part of it, and one with contexts is not allowed
        const std::vector<Symbol*>& fields = type->symbol->fields;
        return std::any_of (fields.begin (), fields.end (),
                            [&] (const Symbol* field)
                            {
                                return !field->isReference && field->type != nullptr &&
                                       !field->type->is (TypeKind::Slice) &&
                                       !field->type->is (TypeKind::Optional) &&
                                       holdsContext (field->type, countsShared);
                            });
    }

    namespace
    {
        /** The variable of a place and its fields, up to what a function hands out. */
        std::vector<const Symbol*>
        findPath (const Node* place)
        {
            std::vector<const Symbol*> path;
            for (; place->kind != NodeKind::Name; place = getOuter (place))
            {
                if (place->kind == NodeKind::Member)
                {
                    // the length of an array or a text is no field, and so is like nothing else
                    const Type* type = place->firstChild->type;
                    path.push_back (type->is (TypeKind::Class)
                                        ? type->symbol->findField (place->lexeme.text)
                                        : nullptr);
                }
                else
                {
                    path.clear (); // it can be any part of that
                }
            }
            path.push_back (place->symbol);
            std::reverse (path.begin (), path.end ());
            return path;
        }
    }

    bool
    arePartsOfEachOther (const Node* first, const Node* second)
    {
        const std::vector<const Symbol*> left = findPath (first);
        const std::vector<const Symbol*> right = findPath (second);
        const std::ptrdiff_t size = std::min (left.size (), right.size ());
        return std::equal (left.begin (), left.begin () + size, right.begin ());
    }

    std::string
    describePlace (const Node* place)
    {
        switch (place->kind)
        {
            case NodeKind::Argument:
                return describePlace (place->firstChild);
            case NodeKind::Name:
                return std::string (place->lexeme.text);
            case NodeKind::Member:
                return describePlace (place->firstChild) + "." + std::string (place->lexeme.text);
            case NodeKind::Index:
                return describePlace (place->firstChild) + "[...]";
            case NodeKind::Call:
                return isReferenceCall (place)
                           ? describePlace (place->firstChild->next) + "." +
                                 (place->symbol->node != nullptr
                                      ? std::string (place->symbol->node->lexeme.text)
                                      : place->symbol->name) +
                                 " ()"
                           : "the result of '" + place->symbol->name + "'";
            default:
                return "this value";
        }
    }

    const Node*
    getNamedContext (const Node* node)
    {
        if (node->kind == NodeKind::Block && node->firstChild != nullptr &&
            node->firstChild->kind == NodeKind::Annotations)
        {
            for (const Node* mark = node->firstChild->firstChild; mark != nullptr;
                 mark = mark->next)
            {
                if (const Node* name = getNamedContext (mark))
                {
                    return name;
                }
            }
            return nullptr;
        }
        return node->kind == NodeKind::Annotation && node->lexeme.text == "context" &&
                       node->firstChild != nullptr &&
                       (node->firstChild->kind == NodeKind::Name ||
                        node->firstChild->kind == NodeKind::Member)
                   ? node->firstChild
                   : nullptr;
    }

    bool
    isLater (const Symbol* symbol)
    {
        return symbol->kind == SymbolKind::Variable && symbol->node != nullptr &&
               symbol->node->kind == NodeKind::Let &&
               symbol->node->lastChild->kind == NodeKind::Unset;
    }

    bool
    hasOrigin (const Symbol* symbol)
    {
        return isAnyException (symbol) || (symbol->isError && symbol->base == nullptr);
    }

    bool
    isAnyException (const Symbol* symbol)
    {
        return symbol->name == std::string (SYSTEM_MODULE) + ":" + EXCEPTION_NAME;
    }

    bool
    Thrown::operator< (const Thrown& other) const
    {
        if (symbol != other.symbol)
        {
            return ByName () (symbol, other.symbol);
        }
        if (isOpen != other.isOpen)
        {
            return other.isOpen;
        }
        return std::lexicographical_compare (without.begin (), without.end (),
                                             other.without.begin (), other.without.end (),
                                             ByName ());
    }

    bool
    Thrown::covers (const Thrown& other) const
    {
        if (!isOpen)
        {
            return !other.isOpen && symbol == other.symbol;
        }
        return isA (other.symbol, symbol) &&
               std::all_of (without.begin (), without.end (), [&] (const Symbol* gone)
                            { return !getCaught (other, gone).has_value (); });
    }

    std::string
    Thrown::describe () const
    {
        std::string text = isAnyException (symbol) ? "any exception" : "'" + symbol->name + "'";
        for (const Symbol* gone : without)
        {
            text += (gone == *without.begin () ? " but not '" : " or '") + gone->name + "'";
        }
        return text;
    }

    bool
    addThrown (Exceptions& exceptions, const Thrown& thrown, const std::string& way)
    {
        for (const auto& [other, itsWay] : exceptions)
        {
            if (other.covers (thrown))
            {
                return false;
            }
        }
        for (auto other = exceptions.begin (); thrown.isOpen && other != exceptions.end (); ++other)
        {
            if (other->first.isOpen && other->first.symbol == thrown.symbol)
            {
                // two for the same class are one, without what both are without
                Thrown both{thrown.symbol, true, {}};
                for (const Symbol* left : thrown.without)
                {
                    for (const Symbol* right : other->first.without)
                    {
                        if (isA (left, right) || isA (right, left))
                        {
                            both.without.insert (isA (left, right) ? left : right);
                        }
                    }
                }
                std::string first = other->second;
                exceptions.erase (other);
                exceptions.emplace (both, first);
                return true;
            }
        }
        exceptions.emplace (thrown, way);
        return true;
    }

    std::optional<Thrown>
    getCaught (const Thrown& thrown, const Symbol* handler)
    {
        if (isA (thrown.symbol, handler))
        {
            return thrown;
        }
        if (!thrown.isOpen || !isA (handler, thrown.symbol))
        {
            return std::nullopt;
        }
        Thrown result{const_cast<Symbol*> (handler), true, {}};
        for (const Symbol* gone : thrown.without)
        {
            if (isA (handler, gone))
            {
                return std::nullopt;
            }
            if (isA (gone, handler))
            {
                result.without.insert (gone);
            }
        }
        return result;
    }

    std::optional<Thrown>
    getUncaught (const Thrown& thrown, const Symbol* handler)
    {
        if (isA (thrown.symbol, handler))
        {
            return std::nullopt;
        }
        Thrown result = thrown;
        if (getCaught (thrown, handler).has_value ())
        {
            for (auto gone = result.without.begin (); gone != result.without.end ();)
            {
                gone = isA (*gone, handler) ? result.without.erase (gone) : std::next (gone);
            }
            result.without.insert (handler);
        }
        return result;
    }

    bool
    canFit (const Node* promise, const Thrown& thrown)
    {
        if (promise->firstChild->next == nullptr)
        {
            return true; // it is about all of them
        }
        for (const Node* exception = promise->lastChild->firstChild; exception != nullptr;
             exception = exception->next)
        {
            if (getCaught (thrown, exception->symbol).has_value ())
            {
                return true;
            }
        }
        return false;
    }

    std::vector<Symbol*>
    getOwnFields (const Symbol* symbol)
    {
        std::vector<Symbol*> fields = symbol->fields;
        if (symbol->base != nullptr)
        {
            fields.erase (fields.begin (),
                          fields.begin () + std::ptrdiff_t (symbol->base->fields.size ()));
        }
        return fields;
    }

    std::vector<const Symbol*>
    getInvariants (const Symbol* symbol)
    {
        std::vector<const Symbol*> result;
        for (; symbol != nullptr; symbol = symbol->base)
        {
            if (symbol->invariant != nullptr)
            {
                result.insert (result.begin (), symbol->invariant);
            }
        }
        return result;
    }

    bool
    isInvariant (const Symbol* function)
    {
        return function->owner != nullptr && function->owner->invariant == function;
    }

    bool
    isReleasing (const Symbol* function)
    {
        return function->owner != nullptr && function->owner->release == function;
    }

    bool
    worksIfBroken (const Symbol* function)
    {
        return isReleasing (function) ||
               (function->owner != nullptr && function->owner->release != nullptr &&
                function->enclosing == nullptr && !function->node->isStatic &&
                function->node->lexeme.text == "isReleased");
    }

    bool
    canBreakInvariant (const Symbol* function)
    {
        return function->kind == SymbolKind::Function && function->owner != nullptr &&
               function->enclosing == nullptr && !function->node->isStatic &&
               !function->isAbstract && !function->parameters.empty () &&
               function->parameters[0]->isMutable && (!function->handsOut () || function->isStep) &&
               !getInvariants (function->owner).empty ();
    }

    namespace
    {
        bool
        holdsOpen (const Type* type, std::set<const Symbol*>& seen)
        {
            while (type->is (TypeKind::Slice) || type->is (TypeKind::Optional))
            {
                type = type->element;
            }
            if (!type->is (TypeKind::Class) || !seen.insert (type->symbol).second)
            {
                return false;
            }
            for (const Symbol* field : type->symbol->fields)
            {
                if (!field->isReference && field->type != nullptr && holdsOpen (field->type, seen))
                {
                    return true;
                }
            }
            return type->symbol->isOpen;
        }
    }

    bool
    holdsOpen (const Type* type)
    {
        std::set<const Symbol*> seen;
        return holdsOpen (type, seen);
    }

    namespace
    {
        bool
        hasInterface (const Symbol* symbol, const Symbol* interface, std::set<const Symbol*>& seen)
        {
            for (; symbol != nullptr && seen.insert (symbol).second; symbol = symbol->base)
            {
                if (symbol == interface)
                {
                    return true;
                }
                for (const Symbol* own : symbol->interfaces)
                {
                    if (hasInterface (own, interface, seen))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        bool
        isPromise (const Instance* instance)
        {
            const Symbol* owner = instance == nullptr ? nullptr : instance->source->owner;
            return owner != nullptr && owner->isInterface;
        }
    }

    bool
    hasInterface (const Symbol* symbol, const Symbol* interface)
    {
        std::set<const Symbol*> seen; // many ways can lead to the same one
        return hasInterface (symbol, interface, seen);
    }

    const Node*
    getWriter (const Node* node)
    {
        while (isPromise (node->instance))
        {
            node = node->instance->use;
        }
        return node;
    }

    std::vector<Node*>
    getContracts (const Symbol* function)
    {
        std::vector<Node*> contracts;
        if (function->overridden != nullptr)
        {
            contracts = getContracts (function->overridden);
        }
        for (Node* node = function->node->firstChild->next->next->next->firstChild; node != nullptr;
             node = node->next)
        {
            contracts.push_back (node);
        }
        return contracts;
    }

    bool
    isLimited (const Symbol* function, std::string_view what)
    {
        const std::vector<Node*> contracts = getContracts (function);
        return std::any_of (contracts.begin (), contracts.end (), [&] (const Node* node)
                            { return node->kind == NodeKind::Never && node->lexeme.text == what; });
    }

    bool
    isQuestion (const Symbol* function)
    {
        return (function->isVirtual || !function->callers.empty ()) &&
               !function->type->is (TypeKind::Nothing) && !function->isReference &&
               !function->changesArguments ();
    }

    bool
    holdsPointers (const Type* type)
    {
        // the objects that links lead to are in a context besides its content
        return type->is (TypeKind::Str) || type->is (TypeKind::Link) || isContextType (type) ||
               holdsSlices (type) ||
               ((type->is (TypeKind::Optional) || isFixed (type)) &&
                holdsPointers (type->element)) ||
               (type->is (TypeKind::Class) &&
                [type] ()
                {
                    for (const Symbol* field : type->symbol->fields)
                    {
                        if (field->type != nullptr && holdsPointers (field->type))
                        {
                            return true;
                        }
                    }
                    return false;
                }());
    }

    bool
    holdsLinks (const Type* type)
    {
        std::set<const Type*> seen; // an object can have an array of its own class
        std::vector<const Type*> open = {type};
        while (!open.empty ())
        {
            const Type* next = open.back ();
            open.pop_back ();
            if (next == nullptr || !seen.insert (next).second)
            {
                continue;
            }
            if (next->is (TypeKind::Link))
            {
                return true;
            }
            // only a 'synchronized' block reaches those in a SharedContext, and has the context
            // itself
            if (next->is (TypeKind::Class) && !isSharedType (next))
            {
                for (const Symbol* field : next->symbol->fields)
                {
                    open.push_back (field->type);
                }
            }
            open.push_back (next->element);
        }
        return false;
    }

    bool
    isOnlyLinks (const Type* type)
    {
        while (type->is (TypeKind::Optional) || type->is (TypeKind::Slice))
        {
            type = type->element;
        }
        return type->is (TypeKind::Link);
    }

    namespace
    {
        /** The place of a context in a field, for which it has a symbol of its own, or nothing. */
        const Node*
        getPlaceOf (const Symbol* context)
        {
            const Node* node = context->node;
            const bool isPlace =
                node != nullptr && (node->kind == NodeKind::Member || node->kind == NodeKind::Call);
            return isPlace && getRoot (node) != nullptr ? node : nullptr;
        }
    }

    const Symbol*
    getHolder (const Symbol* context)
    {
        const Node* place = getPlaceOf (context);
        return place != nullptr ? getRoot (place)->symbol : context;
    }

    bool
    isContextAt (const Symbol* context, const Node* place)
    {
        const Node* own = getPlaceOf (context);
        return own != nullptr ? getRoot (own)->symbol == getRoot (place)->symbol &&
                                    arePartsOfEachOther (own, place)
                              : getRoot (place)->symbol == context;
    }

    bool
    isFixed (const Type* type)
    {
        return type->is (TypeKind::Slice) && type->length >= 0;
    }

    bool
    isInPlace (const Type* type)
    {
        return type->is (TypeKind::Class) || isFixed (type);
    }

    bool
    holdsSlices (const Type* type)
    {
        if (type->is (TypeKind::Slice) && !isFixed (type))
        {
            return true; // several names can share its elements
        }
        if (type->is (TypeKind::Optional) || isFixed (type))
        {
            return holdsSlices (type->element);
        }
        if (type->is (TypeKind::Class))
        {
            if (type->symbol->isOpen)
            {
                return true; // names can share it, and what others add can have some
            }
            for (const Symbol* field : type->symbol->fields)
            {
                // what a field with '&' refers to belongs to somebody else
                if (!field->isReference && field->type != nullptr && holdsSlices (field->type))
                {
                    return true;
                }
            }
        }
        return false;
    }

    bool
    hasChangingSlices (const Type* type)
    {
        if (type->is (TypeKind::Optional) || isFixed (type))
        {
            return hasChangingSlices (type->element);
        }
        if (!type->is (TypeKind::Class) || type->symbol->isOpen)
        {
            return holdsSlices (type);
        }
        for (const Symbol* field : type->symbol->fields)
        {
            if (field->isMutable && !field->isReference && hasChangingSlices (field->type))
            {
                return true;
            }
        }
        return false;
    }
}
