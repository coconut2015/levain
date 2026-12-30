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
#include "node.hpp"

#include <charconv>

namespace levain
{
    std::string_view
    getKindName (NodeKind kind)
    {
        static constexpr std::string_view NAMES[] = {
#define LEVAIN_KIND(name) #name,
            LEVAIN_NODE_KINDS (LEVAIN_KIND)
#undef LEVAIN_KIND
        };
        return NAMES[static_cast<int> (kind)];
    }

    void
    print (std::ostream& out, const Node* node, int depth)
    {
        for (int i = 0; i < depth; ++i)
        {
            out << "  ";
        }
        out << getKindName (node->kind);
        if (!node->lexeme.text.empty ())
        {
            out << ' ' << node->lexeme.text;
        }
        if (node->isMarked)
        {
            out << " (&)";
        }
        out << (node->isPublic ? " public" : "") << (node->isStatic ? " static" : "")
            << (node->isOverride  ? " override"
                : node->isVirtual ? " virtual"
                                  : "")
            << (node->isConst ? " const" : "") << (!node->isAbstract                 ? ""
                                                : node->kind == NodeKind::Class ? " interface"
                                                                                : " = 0")
            << '\n';
        if (node->declaredType != nullptr)
        {
            print (out, node->declaredType, depth + 1);
        }
        for (const Node* child = node->firstChild; child != nullptr; child = child->next)
        {
            print (out, child, depth + 1);
        }
    }

    std::optional<std::uint32_t>
    getCharacter (std::string_view literal)
    {
        std::string_view text = literal.substr (1, literal.size () - 2);
        auto isScalar = [] (std::uint32_t number)
        { return number <= 0x10ffff && (number < 0xd800 || number >= 0xe000); };
        if (text.size () == 2 && text[0] == '\\')
        {
            switch (text[1])
            {
                case 'n':
                    return '\n';
                case 't':
                    return '\t';
                case '"':
                case '\\':
                case '\'':
                    return text[1];
                default:
                    return std::nullopt;
            }
        }
        if (text.size () > 4 && text.compare (0, 3, "\\u{") == 0 && text.back () == '}')
        {
            std::uint32_t number = 0;
            const char* end = text.data () + text.size () - 1;
            std::from_chars_result result = std::from_chars (text.data () + 3, end, number, 16);
            bool isRead = result.ec == std::errc () && result.ptr == end;
            return isRead && isScalar (number) ? std::optional (number) : std::nullopt;
        }
        auto byteAt = [&] (std::size_t i) { return static_cast<unsigned char> (text[i]); };
        std::size_t size = text.empty ()        ? 0
                           : byteAt (0) < 0x80  ? 1
                           : byteAt (0) < 0xc0  ? 0
                           : byteAt (0) < 0xe0  ? 2
                           : byteAt (0) < 0xf0  ? 3
                           : byteAt (0) < 0xf8  ? 4
                                                : 0;
        if (size == 0 || text.size () != size || text[0] == '\\')
        {
            return std::nullopt;
        }
        if (byteAt (0) < 0x20 || byteAt (0) == 0x7f)
        {
            return std::nullopt; // nobody can see it
        }
        std::uint32_t number = size == 1 ? byteAt (0) : byteAt (0) & (0x7f >> size);
        for (std::size_t i = 1; i < size; ++i)
        {
            if ((byteAt (i) & 0xc0) != 0x80)
            {
                return std::nullopt;
            }
            number = number << 6 | (byteAt (i) & 0x3f);
        }
        static const std::uint32_t FIRST[] = {0, 0, 0x80, 0x800, 0x10000};
        return number >= FIRST[size] && isScalar (number) ? std::optional (number) : std::nullopt;
    }

    bool
    isBitOperator (std::string_view op)
    {
        return op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>";
    }

    std::string_view
    getOperator (const Node* assignment)
    {
        std::string_view text = assignment->lexeme.text;
        return text.substr (0, text.size () - 1);
    }
}
