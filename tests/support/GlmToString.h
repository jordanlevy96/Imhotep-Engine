/** @file GlmToString.h Lets a failed doctest check print glm vectors. */
#pragma once

#include <doctest/doctest.h>

#include <glm/glm.hpp>

#include <sstream>

template <glm::length_t L, typename T, glm::qualifier Q>
struct doctest::StringMaker<glm::vec<L, T, Q>>
{
    static String convert(const glm::vec<L, T, Q> &value)
    {
        std::ostringstream out;
        for (glm::length_t i = 0; i < L; ++i)
        {
            out << (i == 0 ? "(" : ", ") << value[i];
        }
        out << ")";
        return out.str().c_str();
    }
};
